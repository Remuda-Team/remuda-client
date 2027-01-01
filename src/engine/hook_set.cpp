#include "engine/hook_set.h"

#include <MinHook.h>

#include <cstring>

namespace remuda {

HookSet::~HookSet() { Remove(); }

bool HookSet::Install(std::span<const HookRequest> requests) {
  if (!installed_.empty() || requests.empty()) return false;
  const MH_STATUS start = MH_Initialize();
  if (start != MH_OK && start != MH_ERROR_ALREADY_INITIALIZED) return false;

  std::vector<void*> created;
  bool ok = true;
  for (const HookRequest& request : requests) {
    if (!request.target || MH_CreateHook(request.target, request.detour, request.original) != MH_OK) {
      ok = false;
      break;
    }
    created.push_back(request.target);
  }
  // MinHook stops the other threads one time for the full queue.
  for (void* target : created) ok = ok && MH_QueueEnableHook(target) == MH_OK;
  ok = ok && MH_ApplyQueued() == MH_OK;
  if (!ok) {
    for (void* target : created) {
      MH_DisableHook(target);
      MH_RemoveHook(target);
    }
    return false;
  }
  for (void* target : created) {
    Installed hook{target, {}};
    std::memcpy(hook.written.data(), target, hook.written.size());
    installed_.push_back(hook);
  }
  return true;
}

bool HookSet::Intact() const {
  for (const Installed& hook : installed_) {
    if (std::memcmp(hook.target, hook.written.data(), hook.written.size()) != 0) return false;
  }
  return !installed_.empty();
}

void HookSet::Remove() {
  for (const Installed& hook : installed_) {
    // Do not write over bytes that are not ours.
    if (std::memcmp(hook.target, hook.written.data(), hook.written.size()) == 0) MH_DisableHook(hook.target);
  }
  installed_.clear();
}

}  // namespace remuda
