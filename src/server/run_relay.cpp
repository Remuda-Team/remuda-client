#include "server/run_relay.h"

namespace remuda {

void RunRelay(UdpSocket& socket, Relay& relay, const std::atomic<bool>& stop) {
  using Clock = std::chrono::steady_clock;
  constexpr auto kTick = std::chrono::milliseconds(100);
  const auto begin = Clock::now();
  const auto now = [&] {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - begin).count());
  };
  const auto send = [&](const std::vector<Outgoing>& all) {
    for (const Outgoing& one : all) socket.Send(one.to, one.bytes);
  };

  auto nextTick = Clock::now();
  while (!stop) {
    if (const auto got = socket.Receive(kTick)) {
      send(relay.OnDatagram(got->first, got->second, now()));
    }
    if (Clock::now() >= nextTick) {
      send(relay.OnTick(now()));
      nextTick = Clock::now() + kTick;
    }
  }
}

}  // namespace remuda
