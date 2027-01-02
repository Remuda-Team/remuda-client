#include "launcher/server_query.h"

#include <optional>
#include <thread>

#include "remuda_net/connection.h"
#include "remuda_net/messages.h"

namespace remuda {

ServerAnswer AskServer(const std::string& address, std::chrono::milliseconds limit) {
  ServerAnswer answer;
  answer.address = net::Resolve(address);
  if (answer.address.empty()) {
    answer.problem = "There is no server with this address. Check the address.";
    return answer;
  }
  net::Client client(answer.address);
  client.Send(net::Encode(net::Query{}));
  std::optional<net::Info> info;
  const auto end = std::chrono::steady_clock::now() + limit;
  while (!info && client.Current() != net::Client::State::Closed && std::chrono::steady_clock::now() < end) {
    client.Poll([&](const net::Bytes& bytes) {
      if (const auto message = net::Decode(bytes); message && std::holds_alternative<net::Info>(*message)) info = std::get<net::Info>(*message);
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  if (!info) {
    answer.problem = "The server did not answer. Check the address, or try again later.";
  } else if (info->version != net::kVersion) {
    answer.problem = info->version > net::kVersion ? "The server uses a newer version of Remuda. Update Remuda."
                                                   : "The server uses an older version of Remuda. Its owner must update it.";
  } else if (info->players >= info->slots) {
    answer.problem = "The server is full. Try again later.";
  }
  if (info) {
    answer.name = info->name;
    answer.players = info->players;
    answer.slots = info->slots;
  }
  return answer;
}

}  // namespace remuda
