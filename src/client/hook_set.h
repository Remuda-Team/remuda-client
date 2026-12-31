#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace remuda {

struct HookRequest {
  void* target;
  void* detour;
  // Receives a pointer that calls the original function.
  void** original;
};

// A group of hooks that is installed and removed as one. Use it from one thread at a time.
class HookSet {
 public:
  HookSet() = default;
  HookSet(const HookSet&) = delete;
  HookSet& operator=(const HookSet&) = delete;
  ~HookSet();

  // Installs every hook, or none of them. If one cannot be put in, the others are taken out
  // again; Remove() then says whether that worked, and Error() what went wrong.
  bool Install(std::span<const HookRequest> requests);
  const char* Error() const { return error_; }

  // True while every hook is still in place exactly as it was written.
  bool Intact() const;

  // Takes the hooks out. True only if every function starts with its original bytes again.
  // A hook that something else has overwritten is left as it is.
  // The original pointers stay valid, because a thread may still be inside a detour.
  bool Remove();

 private:
  // The length of the jump that replaces the start of a function.
  using Patch = std::array<uint8_t, 5>;
  struct Hook {
    void* target;
    Patch original;
    Patch written;
  };

  static Patch ReadPatch(const void* target);

  std::vector<Hook> hooks_;
  const char* error_ = "none";
};

}  // namespace remuda
