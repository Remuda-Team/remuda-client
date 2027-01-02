#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

#include "remuda_net/messages.h"

namespace remuda {

// The connection of the game to its Remuda Server. It has its own thread, so a slow network never stops a frame.
class ServerLink {
 public:
  enum class Status { Connecting, Joined, Full, OtherVersion, NameInUse, NoAnswer, Lost };
  struct View {
    Status status = Status::Connecting;
    net::Welcome welcome;  // correct after Joined
  };
  // `address` is an IP address with a port.
  ServerLink(std::string address, std::string player_name, std::function<void(std::string_view)> report);
  ~ServerLink();  // the server sees that the player leaves
  ServerLink(const ServerLink&) = delete;
  ServerLink& operator=(const ServerLink&) = delete;

  View Current() const;
  // Call it in each frame. The server gets a message only after a change.
  void SetInWorld(bool in_world) { in_world_ = in_world; }

 private:
  void Work(const std::string& address, const std::string& player_name);
  void Set(Status status);

  std::function<void(std::string_view)> report_;
  mutable std::mutex mutex_;
  View view_;
  std::atomic<bool> in_world_{false}, stop_{false};
  std::thread thread_;
};

const char* Name(ServerLink::Status status);

}  // namespace remuda
