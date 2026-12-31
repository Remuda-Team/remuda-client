#include "net/relay_client.h"

#include <format>

namespace remuda {

RelayClient::~RelayClient() { Stop(); }

void RelayClient::Start(uint16_t port) {
  thread_ = std::thread([this, port] { Run(port); });
}

void RelayClient::Stop() {
  stop_ = true;
  if (thread_.joinable()) thread_.join();
}

bool RelayClient::SendGame(uint16_t target, std::span<const uint8_t> packet) {
  if (!Connected() || packet.size() > kMaxPayload) return false;
  outgoing_.Push({Kind::GamePacket, 0, target, 0, {packet.begin(), packet.end()}});
  return true;
}

std::vector<Received> RelayClient::TakeReceived() { return received_.TakeAll(); }

void RelayClient::RequestHost() { answer_ = Answer::Waiting; }

std::optional<bool> RelayClient::TakeHostAnswer() {
  for (const Answer answer : {Answer::Yes, Answer::No}) {
    Answer expected = answer;
    if (answer_.compare_exchange_strong(expected, Answer::None)) return answer == Answer::Yes;
  }
  return std::nullopt;
}

void RelayClient::Run(uint16_t port) {
  using Clock = std::chrono::steady_clock;
  auto socket = UdpSocket::Open(0);
  if (!socket) {
    Say("relay refused reason=no_socket");
    return;
  }
  const Endpoint server{kLocalhost, port};
  const auto send = [&](Message message) {
    message.sender = id_;
    message.token = token_;
    socket->Send(server, Encode(message));
  };

  auto lastHeard = Clock::now();
  auto nextHello = Clock::now();
  auto nextPing = Clock::now();
  auto nextHostRequest = Clock::now();
  while (!stop_) {
    const auto now = Clock::now();
    if (!Connected()) {
      if (now >= nextHello) {
        send({Kind::Hello});
        nextHello = now + timing_.retry;
      }
    } else {
      if (now - lastHeard >= timing_.silence) {
        Say("relay lost reason=silence");
        break;
      }
      for (auto& message : outgoing_.TakeAll()) send(std::move(message));
      if (now >= nextPing) {
        send({Kind::Ping});
        nextPing = now + timing_.ping;
      }
      if (answer_ == Answer::Waiting && now >= nextHostRequest) {
        send({Kind::HostRequest});
        nextHostRequest = now + timing_.retry;
      }
    }

    // A short wait, because packets to send can turn up at any moment.
    auto got = socket->Receive(std::chrono::milliseconds(1));
    bool open = true;
    while (got && open) {
      if (got->first == server) {
        // Before the welcome there is no token to compare with.
        auto message = Decode(got->second);
        if (message && (!Connected() || message->token == token_)) {
          lastHeard = Clock::now();
          open = OnMessage(std::move(*message));
        }
      }
      got = open ? socket->Receive(std::chrono::milliseconds(0)) : std::nullopt;
    }
    if (!open) break;
  }

  if (stop_ && Connected()) send({Kind::Bye});
  id_ = 0;
}

bool RelayClient::OnMessage(Message message) {
  if (!Connected()) {
    if (message.kind == Kind::Welcome && message.target != 0) {
      token_ = message.token;
      id_ = message.target;
      Say(std::format("relay connected player={}", message.target));
    }
    if (message.kind != Kind::Bye) return true;
    Say("relay refused reason=full");
    return false;
  }
  switch (message.kind) {
    case Kind::GamePacket:
      if (message.target == id_) received_.Push({message.sender, std::move(message.payload)});
      return true;
    case Kind::HostAnswer: {
      const bool yes = message.payload == std::vector<uint8_t>{1};
      Answer expected = Answer::Waiting;
      answer_.compare_exchange_strong(expected, yes ? Answer::Yes : Answer::No);
      return true;
    }
    case Kind::Bye: Say("relay lost reason=closed"); return false;
    default: return true;
  }
}

}  // namespace remuda
