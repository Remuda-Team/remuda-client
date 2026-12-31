#include "client/host_trigger.h"

#include <format>

#include "client/game_memory.h"

namespace remuda {
namespace {

constexpr size_t kPlayerSize = 0x7a0;
constexpr size_t kPlayerLocalIndex = 0x48;
// Who the player is. The game keeps the number of an account in one of two places, by its type.
constexpr size_t kPlayerFirstId = 0x20;
constexpr size_t kPlayerSecondId = 0x28;
constexpr size_t kPlayerLongNumber = 0x30;
constexpr size_t kPlayerShortNumber = 0x38;
constexpr size_t kPlayerType = 0x40;
constexpr uint8_t kLongNumberType = 1;
constexpr uint8_t kShortNumberType = 4;
constexpr size_t kSessionPlaces = 2;
constexpr size_t kSessionPlaceSize = 0x3350;
constexpr size_t kPlaceInUse = 0x8;
constexpr size_t kPlaceClosing = 0xb;
// What a session is about, for matchmaking. This is the game's own way to say "nothing": no mode, no
// type, and no values. The game does not accept zeros for the first two, but does not notice that
// it failed either. It then hosts with a slot count of -1 and crashes.
struct Attributes {
  int32_t mode = -1;
  int32_t type = -1;
  uint8_t values[72] = {};
};
static_assert(sizeof(Attributes) == 80);
constexpr int kSlots = 16;

const char* Name(HostBlock block) {
  switch (block) {
    case HostBlock::None: return "none";
    case HostBlock::NoManager: return "no_manager";
    case HostBlock::NetworkNotRunning: return "network_not_running";
    case HostBlock::NoAllocator: return "no_allocator";
    case HostBlock::NoPlayer: return "no_player";
    case HostBlock::SessionBusy: return "session_busy";
    case HostBlock::NoRelay: return "no_relay";
    case HostBlock::NoMultiplayer: return "no_multiplayer";
  }
  return "unknown";
}

// The check the game makes when it sets up a session. There too it ignores a failure.
bool HasIdentity(uint64_t player) {
  uint64_t first = 0;
  uint64_t second = 0;
  uint64_t longNumber = 0;
  uint32_t shortNumber = 0;
  uint8_t type = 0;
  if (!SafeRead(player + kPlayerFirstId, first) || !SafeRead(player + kPlayerSecondId, second) ||
      !SafeRead(player + kPlayerLongNumber, longNumber) ||
      !SafeRead(player + kPlayerShortNumber, shortNumber) ||
      !SafeRead(player + kPlayerType, type) || first == ~uint64_t{0} || second == ~uint64_t{0}) {
    return false;
  }
  return (type == kLongNumberType && longNumber != 0) ||
         (type == kShortNumberType && shortNumber != 0);
}

void* FirstLocalPlayer(std::span<const uint8_t> image, uint64_t manager) {
  uint64_t holder = 0;
  uint64_t players = 0;
  int index = -1;
  if (!ReadImagePointer(image, kIndexHolderPointer, holder) || holder == 0 ||
      !SafeRead(holder + kHolderPlayerIndex, index) || index < 0 ||
      !SafeRead(manager + kManagerPlayers, players) || players == 0) {
    return nullptr;
  }
  const uint64_t player = players + static_cast<uint64_t>(index) * kPlayerSize;
  int localIndex = -1;
  // The game only hosts for local player 0.
  if (!SafeRead(player + kPlayerLocalIndex, localIndex) || localIndex != 0) return nullptr;
  if (!HasIdentity(player)) return nullptr;
  return reinterpret_cast<void*>(player);
}

bool HasFreeSession(uint64_t manager) {
  uint64_t sessions = 0;
  if (!SafeRead(manager + kManagerSessions, sessions) || sessions == 0) return false;
  for (size_t i = 0; i < kSessionPlaces; ++i) {
    const uint64_t place = sessions + i * kSessionPlaceSize;
    uint8_t inUse = 1;
    uint8_t closing = 1;
    if (SafeRead(place + kPlaceInUse, inUse) && SafeRead(place + kPlaceClosing, closing) &&
        inUse == 0 && closing == 0) {
      return true;
    }
  }
  return false;
}

// Fills in the parts about the game's multiplayer system.
void ReadMultiplayer(std::span<const uint8_t> image, GameView& view) {
  uint64_t multiplayer = 0;
  uint64_t objects = 0;
  uint8_t started = 0;
  if (ReadImagePointer(image, kMultiplayerPointer, multiplayer) && multiplayer != 0) {
    view.multiplayerManager = reinterpret_cast<void*>(multiplayer);
    view.multiplayerStarted = SafeRead(multiplayer + kMultiplayerStarted, started) && started != 0;
  }
  view.multiplayerObjects = ReadImagePointer(image, kMultiplayerObjects, objects) && objects != 0;
}

}  // namespace

GameView ReadGameView(std::span<const uint8_t> image) {
  GameView view;
  uint64_t manager = 0;
  if (!ReadImagePointer(image, kManagerPointer, manager) || manager == 0) return view;
  view.manager = true;
  int netState = 0;
  view.networkRunning = SafeRead(manager + kManagerNetState, netState) && netState >= 1;
  uint64_t allocator = 0;
  view.allocator = ReadImagePointer(image, kAllocatorPointer, allocator) && allocator != 0;
  view.player = FirstLocalPlayer(image, manager);
  view.sessionFree = HasFreeSession(manager);
  ReadMultiplayer(image, view);
  return view;
}

HostBlock CheckReady(const GameView& game, bool relayConnected) {
  if (!game.manager) return HostBlock::NoManager;
  if (!game.networkRunning) return HostBlock::NetworkNotRunning;
  if (!game.allocator) return HostBlock::NoAllocator;
  if (!game.player) return HostBlock::NoPlayer;
  if (!game.sessionFree) return HostBlock::SessionBusy;
  if (!relayConnected) return HostBlock::NoRelay;
  if (!game.multiplayerStarted || !game.multiplayerObjects) return HostBlock::NoMultiplayer;
  return HostBlock::None;
}

std::optional<std::string> HostTrigger::OnFrame() {
  if (!requested_.exchange(false)) return std::nullopt;
  GameView game = ReadGameView(image_);
  // Our own session, or an attempt that is still going on.
  if (bridge_.Session() || bridge_.CurrentStage() != SessionBridge::Stage::Idle) {
    game.sessionFree = false;
  }
  const HostBlock block = CheckReady(game, relay_.Connected());
  if (block == HostBlock::NoMultiplayer && game.multiplayerManager && !game.multiplayerStarted) {
    if (log_) log_("multiplayer starting");
    startMultiplayer_(game.multiplayerManager);
    const bool ready = CheckReady(ReadGameView(image_), true) == HostBlock::None;
    return std::format("multiplayer started={}", ready ? 1 : 0);
  }
  if (block != HostBlock::None) return std::format("host blocked={}", Name(block));

  const int8_t slot = 0;
  alignas(16) const Attributes attributes;
  bridge_.Arm();
  // With `lan` true this function does not ask whether the player is signed in. Nothing in the
  // game is changed for that.
  const bool hosting = static_cast<uint8_t>(hostSession_(game.player, &slot, &attributes, kSlots, 0,
                                                         /*lan=*/true, /*flag=*/false)) != 0;
  if (!hosting) bridge_.Disarm();
  asked_ = true;
  return std::format("host asked result={}", hosting ? 1 : 0);
}

}  // namespace remuda
