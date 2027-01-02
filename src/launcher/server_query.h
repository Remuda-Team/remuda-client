#pragma once

#include <chrono>
#include <string>

namespace remuda {

struct ServerAnswer {
  std::string problem;  // for the player. Empty if the server can take the player
  std::string address;  // the IP address with the port
  std::string name;
  int players = 0, slots = 0;
};

// Asks a server for its name and its free places. `address` is a name or an IP address, with a port.
ServerAnswer AskServer(const std::string& address, std::chrono::milliseconds limit = std::chrono::seconds(8));

}  // namespace remuda
