#include "client/hook_set.h"

#include <MinHook.h>

#include <cstring>

namespace remuda {
namespace {

// Creates a hook without switching it on. If an earlier set hooked the same function, its
// leftover entry is replaced.
MH_STATUS Create(const HookRequest& request) {
  const MH_STATUS status = MH_CreateHook(request.target, request.detour, request.original);
  if (status != MH_ERROR_ALREADY_CREATED) return status;
  const MH_STATUS removed = MH_RemoveHook(request.target);
  if (removed != MH_OK) return removed;
  return MH_CreateHook(request.target, request.detour, request.original);
}

bool HasTwice(std::span<const HookRequest> requests) {
  for (size_t i = 0; i < requests.size(); ++i) {
    for (size_t j = i + 1; j < requests.size(); ++j) {
      if (requests[i].target == requests[j].target) return true;
    }
  }
  return false;
}

}  // namespace

HookSet::~HookSet() { Remove(); }

HookSet::Patch HookSet::ReadPatch(const void* target) {
  Patch patch;
  std::memcpy(patch.data(), target, patch.size());
  return patch;
}

bool HookSet::Install(std::span<const HookRequest> requests) {
  if (!hooks_.empty() || requests.empty() || HasTwice(requests)) {
    error_ = "BAD_REQUEST";
    return false;
  }

  MH_STATUS status = MH_Initialize();
  if (status == MH_ERROR_ALREADY_INITIALIZED) status = MH_OK;
  for (const HookRequest& request : requests) {
    if (status == MH_OK) status = Create(request);
    if (status != MH_OK) break;
    hooks_.push_back({request.target, ReadPatch(request.target), {}});
  }
  for (const Hook& hook : hooks_) {
    if (status == MH_OK) status = MH_QueueEnableHook(hook.target);
  }
  if (status == MH_OK) status = MH_ApplyQueued();
  error_ = MH_StatusToString(status);

  constexpr uint8_t kJump = 0xe9;
  for (Hook& hook : hooks_) {
    hook.written = ReadPatch(hook.target);
    // Something may have put the original bytes back already. Those must not pass for a hook.
    if (status == MH_OK && (hook.written[0] != kJump || hook.written == hook.original)) {
      status = MH_UNKNOWN;
      error_ = "CHANGED_AT_ONCE";
    }
  }
  if (status == MH_OK) return true;
  // MinHook would otherwise try the ones that failed again the next time anything is installed.
  for (const Hook& hook : hooks_) MH_QueueDisableHook(hook.target);
  Remove();
  return false;
}

bool HookSet::Intact() const {
  for (const Hook& hook : hooks_) {
    if (ReadPatch(hook.target) != hook.written) return false;
  }
  return true;
}

bool HookSet::Remove() {
  // Only switch the hooks off. Freeing them would pull the original pointers out from under a
  // thread that is still inside a detour.
  for (const Hook& hook : hooks_) {
    if (ReadPatch(hook.target) == hook.written) MH_DisableHook(hook.target);
  }
  // Believe the bytes, not the return values. What is still changed stays on the list.
  std::erase_if(hooks_, [](const Hook& hook) { return ReadPatch(hook.target) == hook.original; });
  return hooks_.empty();
}

}  // namespace remuda
