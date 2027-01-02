#include "session/session_start.h"

#include <format>

namespace remuda {
namespace {
constexpr std::size_t kNetworkState = 0x4c, kPlayers = 0xcf0, kSessions = 0xcf8;
constexpr std::size_t kIndexInHolder = 0x2938;
constexpr std::size_t kPlayerSize = 0x7a0, kFirstId = 0x20, kSecondId = 0x28, kLongNumber = 0x30, kShortNumber = 0x38, kNumberType = 0x40,
                      kLocalIndex = 0x48;
constexpr std::uint8_t kLongType = 1, kShortType = 4;
constexpr std::size_t kSessionSize = 0x3350, kInUse = 0x8, kClosing = 0xb;

// The game makes the same check later, but it ignores a failure and then crashes.
bool HasIdentity(const std::uint8_t* player) {
  std::uint64_t first = ~0ull, second = ~0ull, long_number = 0;
  std::uint32_t short_number = 0;
  std::uint8_t type = 0;
  if (!SafeRead(player + kFirstId, first) || !SafeRead(player + kSecondId, second) || !SafeRead(player + kLongNumber, long_number) ||
      !SafeRead(player + kShortNumber, short_number) || !SafeRead(player + kNumberType, type)) {
    return false;
  }
  if (first == ~0ull || second == ~0ull) return false;
  return (type == kLongType && long_number != 0) || (type == kShortType && short_number != 0);
}

bool HasFreePlace(const std::uint8_t* network) {
  const std::uint8_t* sessions = ReadPointer(network + kSessions);
  for (int i = 0; sessions && i < 2; ++i) {
    const std::uint8_t* place = sessions + i * kSessionSize;
    std::uint8_t used = 1, closing = 1;
    if (SafeRead(place + kInUse, used) && SafeRead(place + kClosing, closing) && used == 0 && closing == 0) return true;
  }
  return false;
}
}  // namespace

const char* Name(SessionBlock block) {
  switch (block) {
    case SessionBlock::None: return "none";
    case SessionBlock::NoNetwork: return "no_network";
    case SessionBlock::NetworkNotReady: return "network_not_ready";
    case SessionBlock::NoMemory: return "no_memory";
    case SessionBlock::NoPlayer: return "no_player";
    case SessionBlock::NoFreePlace: return "no_free_place";
    case SessionBlock::NoMultiplayer: return "no_multiplayer";
  }
  return "unknown";
}

void* LocalPlayer(const std::uint8_t* image, const SessionData& data) {
  const std::uint8_t* network = ReadPointer(image + data.network);
  const std::uint8_t* holder = ReadPointer(image + data.player_index);
  std::uint8_t* players = network ? ReadPointer(network + kPlayers) : nullptr;
  std::int32_t index = -1, local = -1;
  if (!holder || !players || !SafeRead(holder + kIndexInHolder, index) || index < 0) return nullptr;
  std::uint8_t* player = players + static_cast<std::size_t>(index) * kPlayerSize;
  // The game hosts only for the local player 0.
  return SafeRead(player + kLocalIndex, local) && local == 0 && HasIdentity(player) ? player : nullptr;
}

SessionBlock CheckSession(const std::uint8_t* image, const SessionData& data) {
  const std::uint8_t* network = ReadPointer(image + data.network);
  if (!network) return SessionBlock::NoNetwork;
  std::int32_t state = 0;
  if (!SafeRead(network + kNetworkState, state) || state < 1) return SessionBlock::NetworkNotReady;
  if (!ReadPointer(image + data.allocator)) return SessionBlock::NoMemory;
  if (!LocalPlayer(image, data)) return SessionBlock::NoPlayer;
  if (!HasFreePlace(network)) return SessionBlock::NoFreePlace;
  const std::uint8_t* multiplayer = ReadPointer(image + data.multiplayer);
  std::uint8_t mark = 0;
  if (!multiplayer || !SafeRead(multiplayer + kMultiplayerMark, mark) || mark == 0 || !ReadPointer(image + data.objects)) {
    return SessionBlock::NoMultiplayer;
  }
  return SessionBlock::None;
}

SessionStart::Step SessionStart::OnFrame(Duration now) {
  if (step_ != Step::Waiting) return step_;
  if (!begun_) {
    begun_ = true;
    begin_ = now;
  }
  const SessionBlock block = CheckSession(image_, data_);
  if (block == SessionBlock::None) {
    const bool asked = calls_.host(LocalPlayer(image_, data_));
    report_(asked ? "session asked=1" : "session asked=0");
    return step_ = asked ? Step::Asked : Step::Failed;
  }
  std::uint8_t* multiplayer = ReadPointer(image_ + data_.multiplayer);
  if (block == SessionBlock::NoMultiplayer && multiplayer && !multiplayer_asked_) {
    multiplayer_asked_ = true;
    report_("session multiplayer=starting");  // before the call: a crash then shows its place
    calls_.start_multiplayer(multiplayer);
  } else if (now - begin_ > kLimit) {
    report_(std::format("session failed blocked={}", Name(block)));
    step_ = Step::Failed;
  }
  return step_;
}

}  // namespace remuda
