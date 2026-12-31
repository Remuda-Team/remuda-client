#pragma once

#include <atomic>

#include "net/udp_socket.h"
#include "server/relay.h"

namespace remuda {

// Runs the relay on a socket until `stop` is true.
void RunRelay(UdpSocket& socket, Relay& relay, const std::atomic<bool>& stop);

}  // namespace remuda
