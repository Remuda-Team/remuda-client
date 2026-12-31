#include "net/udp_socket.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>

namespace remuda {
namespace {

// Longer than any real datagram, so that one that is too long still looks too long.
constexpr int kBufferSize = 2048;

// Documented by Microsoft, but not in every version of the headers.
constexpr DWORD kUdpConnReset = _WSAIOW(IOC_VENDOR, 12);

bool StartWinsock() {
  static const bool started = [] {
    WSADATA data;
    return WSAStartup(MAKEWORD(2, 2), &data) == 0;
  }();
  return started;
}

sockaddr_in ToSockaddr(Endpoint endpoint) {
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(endpoint.ip);
  address.sin_port = htons(endpoint.port);
  return address;
}

}  // namespace

std::optional<UdpSocket> UdpSocket::Open(uint16_t port) {
  if (!StartWinsock()) return std::nullopt;
  const SOCKET handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (handle == INVALID_SOCKET) return std::nullopt;
  UdpSocket result(handle, 0);

  // Otherwise another program could share the port and read our traffic.
  const BOOL exclusive = TRUE;
  setsockopt(handle, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive),
             sizeof(exclusive));
  // Otherwise sending to a program that is gone makes the next receive fail.
  BOOL reportReset = FALSE;
  DWORD unused = 0;
  WSAIoctl(handle, kUdpConnReset, &reportReset, sizeof(reportReset), nullptr, 0, &unused,
           nullptr, nullptr);

  sockaddr_in address = ToSockaddr({kLocalhost, port});
  int size = sizeof(address);
  if (bind(handle, reinterpret_cast<sockaddr*>(&address), size) != 0 ||
      getsockname(handle, reinterpret_cast<sockaddr*>(&address), &size) != 0) {
    return std::nullopt;
  }
  result.port_ = ntohs(address.sin_port);
  return result;
}

UdpSocket::UdpSocket(UdpSocket&& other) noexcept
    : handle_(std::exchange(other.handle_, INVALID_SOCKET)), port_(other.port_) {}

UdpSocket& UdpSocket::operator=(UdpSocket&& other) noexcept {
  std::swap(handle_, other.handle_);
  std::swap(port_, other.port_);
  return *this;
}

UdpSocket::~UdpSocket() {
  if (handle_ != INVALID_SOCKET) closesocket(handle_);
}

bool UdpSocket::Send(Endpoint to, std::span<const uint8_t> bytes) {
  const sockaddr_in address = ToSockaddr(to);
  const int size = static_cast<int>(bytes.size());
  return sendto(handle_, reinterpret_cast<const char*>(bytes.data()), size, 0,
                reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == size;
}

std::optional<std::pair<Endpoint, std::vector<uint8_t>>> UdpSocket::Receive(
    std::chrono::milliseconds timeout) {
  using Clock = std::chrono::steady_clock;
  const auto end = Clock::now() + timeout;
  for (;;) {
    const auto left = std::max(
        std::chrono::duration_cast<std::chrono::milliseconds>(end - Clock::now()),
        std::chrono::milliseconds(0));
    WSAPOLLFD poll{handle_, POLLRDNORM, 0};
    if (WSAPoll(&poll, 1, static_cast<INT>(left.count())) <= 0) return std::nullopt;

    std::vector<uint8_t> bytes(kBufferSize);
    sockaddr_in from{};
    int fromSize = sizeof(from);
    const int size = recvfrom(handle_, reinterpret_cast<char*>(bytes.data()), kBufferSize, 0,
                              reinterpret_cast<sockaddr*>(&from), &fromSize);
    if (size >= 0) bytes.resize(static_cast<size_t>(size));
    if (size >= 0 || WSAGetLastError() == WSAEMSGSIZE) {
      return std::pair{Endpoint{ntohl(from.sin_addr.s_addr), ntohs(from.sin_port)},
                       std::move(bytes)};
    }
    if (Clock::now() >= end) return std::nullopt;
    Sleep(1);
  }
}

}  // namespace remuda
