#include "net/server_link.h"

#include <chrono>
#include <format>

#include "remuda_net/connection.h"

namespace remuda {
namespace {
constexpr auto kAnswerLimit = std::chrono::seconds(10);
constexpr auto kPoll = std::chrono::milliseconds(5);
}  // namespace

const char* Name(ServerLink::Status status) {
  switch (status) {
    case ServerLink::Status::Connecting: return "connecting";
    case ServerLink::Status::Joined: return "joined";
    case ServerLink::Status::Full: return "full";
    case ServerLink::Status::OtherVersion: return "other_version";
    case ServerLink::Status::NameInUse: return "name_in_use";
    case ServerLink::Status::NoAnswer: return "no_answer";
    case ServerLink::Status::Lost: return "lost";
  }
  return "unknown";
}

ServerLink::ServerLink(std::string address, std::string player_name, std::function<void(std::string_view)> report)
    : report_(std::move(report)), thread_([this, address = std::move(address), name = std::move(player_name)] { Work(address, name); }) {}

ServerLink::~ServerLink() {
  stop_ = true;
  thread_.join();
}

ServerLink::View ServerLink::Current() const {
  std::lock_guard lock(mutex_);
  return view_;
}

void ServerLink::Set(Status status) {
  {
    std::lock_guard lock(mutex_);
    view_.status = status;
  }
  report_(std::format("server status={}", Name(status)));
}

void ServerLink::Work(const std::string& address, const std::string& player_name) {
  net::Client client(address);
  client.Send(net::Encode(net::Hello{.player_name = player_name}));
  const auto end = std::chrono::steady_clock::now() + kAnswerLimit;
  Status status = Status::Connecting;
  bool told_in_world = false;
  while (!stop_) {
    Status next = status;
    client.Poll([&](const net::Bytes& bytes) {
      const auto message = net::Decode(bytes);
      if (!message || next != Status::Connecting) return;  // this version expects only one answer
      if (const auto* welcome = std::get_if<net::Welcome>(&*message)) {
        std::lock_guard lock(mutex_);
        view_.welcome = *welcome;
        next = Status::Joined;
      } else if (const auto* refused = std::get_if<net::Refused>(&*message)) {
        next = refused->reason == net::Reason::Full ? Status::Full : refused->reason == net::Reason::Version ? Status::OtherVersion : Status::NameInUse;
      }
    });
    if (client.Current() == net::Client::State::Closed) {
      if (next == Status::Connecting) next = Status::NoAnswer;
      if (next == Status::Joined) next = Status::Lost;
    } else if (next == Status::Connecting && std::chrono::steady_clock::now() >= end) {
      next = Status::NoAnswer;
    }
    if (next != status) Set(status = next);
    if (status != Status::Connecting && status != Status::Joined) return;
    if (const bool in_world = in_world_; status == Status::Joined && in_world != told_in_world) {
      told_in_world = in_world;
      client.Send(net::Encode(net::State{in_world ? net::PlayerState::InWorld : net::PlayerState::Loading}));
    }
    std::this_thread::sleep_for(kPoll);
  }
}

}  // namespace remuda
