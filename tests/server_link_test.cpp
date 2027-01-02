#include "net/server_link.h"

#include <doctest/doctest.h>

#include <memory>

#include "false_server.h"
#include "launcher/server_query.h"

using namespace remuda;
using namespace std::chrono_literals;
using Status = ServerLink::Status;

namespace {
constexpr std::uint16_t kPort = 30998;
const std::string kHere = "127.0.0.1:30998";
const net::Welcome kWelcome{.player = 4, .session = 1, .spawn = {1, 2, 3, 4}};

net::Bytes Accept(const net::Message& message) {
  return std::holds_alternative<net::Hello>(message) ? net::Encode(kWelcome) : net::Bytes{};
}
template <typename Done>
bool Wait(Done done, std::chrono::milliseconds limit = 5s) {
  for (const auto end = std::chrono::steady_clock::now() + limit; std::chrono::steady_clock::now() < end; std::this_thread::sleep_for(5ms)) {
    if (done()) return true;
  }
  return done();
}
void Quiet(std::string_view) {}
}  // namespace

TEST_CASE("the game joins the server, tells its state after each change, and leaves") {
  FalseServer server(kPort, Accept);
  auto link = std::make_unique<ServerLink>(kHere, "John", Quiet);
  REQUIRE(Wait([&] { return link->Current().status == Status::Joined; }));
  CHECK((link->Current().welcome == kWelcome));
  link->SetInWorld(true);
  REQUIRE(Wait([&] { return server.Got().size() == 2; }));
  link->SetInWorld(true);
  std::this_thread::sleep_for(50ms);
  link->SetInWorld(false);
  REQUIRE(Wait([&] { return server.Got().size() == 3; }));
  const std::vector<net::Message> expected{net::Hello{.player_name = "John"}, net::State{net::PlayerState::InWorld}, net::State{net::PlayerState::Loading}};
  CHECK((server.Got() == expected));
  link.reset();
  CHECK(Wait([&] { return server.Left() == 1; }));
}

TEST_CASE("each refusal has its own status") {
  const std::pair<net::Reason, Status> cases[] = {
      {net::Reason::Full, Status::Full}, {net::Reason::Version, Status::OtherVersion}, {net::Reason::NameInUse, Status::NameInUse}};
  for (const auto& [reason, status] : cases) {
    FalseServer server(kPort, [&](const net::Message&) { return net::Encode(net::Refused{reason}); });
    ServerLink link(kHere, "John", Quiet);
    CHECK(Wait([&] { return link.Current().status != Status::Connecting; }));
    CHECK((link.Current().status == status));
  }
}

TEST_CASE("the game sees a server that stops") {
  auto server = std::make_unique<FalseServer>(kPort, Accept);
  ServerLink link(kHere, "John", Quiet);
  REQUIRE(Wait([&] { return link.Current().status == Status::Joined; }));
  server.reset();
  CHECK(Wait([&] { return link.Current().status == Status::Lost; }));
}

TEST_CASE("a server that is off, or that gives no answer, ends the attempt") {
  ServerLink off("127.0.0.1:30997", "John", Quiet);
  FalseServer silent(kPort, [](const net::Message&) { return net::Bytes{}; });
  ServerLink link(kHere, "John", Quiet);
  CHECK(Wait([&] { return off.Current().status == Status::NoAnswer && link.Current().status == Status::NoAnswer; }, 13s));
}

TEST_CASE("the launcher asks a server before it starts the game") {
  net::Info info{.players = 1, .slots = 2, .name = "Armadillo"};
  std::string problem;
  SUBCASE("free") {}
  SUBCASE("full") {
    info.players = 2;
    problem = "full";
  }
  {
    FalseServer server(kPort, [&](const net::Message&) { return net::Encode(info); });
    const ServerAnswer answer = AskServer("localhost:30998");
    CHECK(answer.address == kHere);
    CHECK(answer.name == "Armadillo");
    CHECK(answer.problem.empty() == problem.empty());
    CHECK(answer.problem.find(problem) != std::string::npos);
  }
  CHECK(AskServer(kHere, 300ms).problem.find("did not answer") != std::string::npos);
  CHECK(AskServer("no-such-name.invalid:1").problem.find("no server") != std::string::npos);
}

TEST_CASE("a server with another version gives a clear answer") {
  FalseServer server(kPort, [](const net::Message&) { return net::Bytes{2, 9, 0, 1, 1}; });
  CHECK(AskServer(kHere).problem.find("newer version") != std::string::npos);
}
