#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace remuda {

struct HookRequest {
  void* target;
  void* detour;
  void** original;  // receives the address that calls the original function
};

// Installs hooks as one group: all of them or none.
class HookSet {
 public:
  HookSet() = default;
  ~HookSet();
  HookSet(const HookSet&) = delete;
  HookSet& operator=(const HookSet&) = delete;

  bool Install(std::span<const HookRequest> requests);

  // True while each hook still has the bytes that Install wrote.
  bool Intact() const;

  // Turns the hooks off. A hook that somebody else changed is left alone.
  // The path to the original function stays valid, because a thread can still be in it.
  void Remove();

 private:
  struct Installed {
    void* target;
    std::array<std::uint8_t, 5> written;
  };
  std::vector<Installed> installed_;
};

}  // namespace remuda
