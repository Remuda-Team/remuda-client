#pragma once

#include <atomic>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include "remuda_net/connection.h"
#include "remuda_net/messages.h"

// A small server on this computer, on its own thread. `answer` gives the reply to each message, or an empty result.
class FalseServer {
 public:
  using Answer = std::function<remuda::net::Bytes(const remuda::net::Message&)>;
  FalseServer(std::uint16_t port, Answer answer) : thread_([this, port, answer = std::move(answer)] { Work(port, answer); }) {
    while (!ready_) std::this_thread::yield();
  }
  ~FalseServer() {
    stop_ = true;
    thread_.join();
  }
  std::vector<remuda::net::Message> Got() const {
    std::lock_guard lock(mutex_);
    return got_;
  }
  int Left() const { return left_; }

 private:
  void Work(std::uint16_t port, const Answer& answer) {
    remuda::net::Listener* self = nullptr;
    remuda::net::Listener listener(port, 8,
                                   {[](auto) {},
                                    [&](auto id, const auto& bytes) {
                                      const auto message = remuda::net::Decode(bytes);
                                      if (!message) return;
                                      {
                                        std::lock_guard lock(mutex_);
                                        got_.push_back(*message);
                                      }
                                      self->Send(id, answer(*message));
                                    },
                                    [this](auto) { ++left_; }});
    self = &listener;
    ready_ = true;
    while (!stop_) {
      listener.Poll();
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
  }
  std::atomic<bool> ready_{false}, stop_{false};
  std::atomic<int> left_{0};
  mutable std::mutex mutex_;
  std::vector<remuda::net::Message> got_;
  std::thread thread_;
};
