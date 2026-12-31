#include <winsock2.h>
#include <windows.h>

#include <bcrypt.h>

#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <string_view>

#include "server/run_relay.h"

namespace {

std::atomic<bool> stop = false;

BOOL WINAPI OnConsoleEvent(DWORD) {
  stop = true;
  return TRUE;
}

uint64_t NewToken() {
  uint64_t token = 0;
  while (token == 0) {
    if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&token), sizeof(token),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) {
      // Without real random numbers anyone could pretend to be a player.
      std::fputs("Windows could not provide random numbers.\n", stderr);
      std::exit(1);
    }
  }
  return token;
}

}  // namespace

int main(int argc, char** argv) {
  uint16_t port = 29210;
  if (argc != 1) {
    const std::string_view text = argc == 3 ? argv[2] : "";
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), port);
    if (argc != 3 || std::string_view(argv[1]) != "--port" || error != std::errc{} ||
        end != text.data() + text.size() || port == 0) {
      std::puts("usage: remuda-server [--port 29210]");
      return 2;
    }
  }

  const auto print = [](const std::string& line) {
    std::puts(line.c_str());
    std::fflush(stdout);
  };
  auto socket = remuda::UdpSocket::Open(port);
  if (!socket) {
    print("Port " + std::to_string(port) + " is not available. Is the server already running?");
    return 1;
  }
  SetConsoleCtrlHandler(OnConsoleEvent, TRUE);
  remuda::Relay relay(NewToken, print);
  print("Listening on 127.0.0.1:" + std::to_string(port));
  remuda::RunRelay(*socket, relay, stop);
  print("Stopped.");
  return 0;
}
