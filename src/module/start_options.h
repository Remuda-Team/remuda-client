#pragma once

#include <cstdint>
#include <string>

namespace remuda {

// What the launcher asks from the module. It is in shared memory with the name Local\RemudaStart-<pid>.
struct StartOptions {
  bool world = false;      // start directly in the open world, without the menus
  bool session = false;    // host a session in that world. It needs `world`
  bool test_kill = false;  // for tests: the event Local\RemudaKill-<pid> kills the player
  std::string server;      // the IP address with the port of the Remuda Server. Empty: play without a server
  std::string player_name;
  bool operator==(const StartOptions&) const = default;
};

// For the launcher. The options exist while this object exists.
class StartOptionsWriter {
 public:
  StartOptionsWriter(std::uint32_t process_id, const StartOptions& options);
  ~StartOptionsWriter();
  StartOptionsWriter(const StartOptionsWriter&) = delete;
  StartOptionsWriter& operator=(const StartOptionsWriter&) = delete;
  bool Ok() const { return mapping_ != nullptr; }

 private:
  void* mapping_ = nullptr;
};

// For the module. All options are off if the launcher wrote none.
StartOptions ReadStartOptions(std::uint32_t process_id);

}  // namespace remuda
