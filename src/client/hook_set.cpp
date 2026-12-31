#include "client/hook_set.h"

#include <MinHook.h>

#include <cstring>

namespace remuda {
namespace {

// Creates a hook without switching it on. If an earlier set hooked the same function, its
// leftover entry is replaced.
bool Create(const HookRequest& request) {
  MH_STATUS status = MH_CreateHook(request.target, request.detour, request.original);
  if (status == MH_ERROR_ALREADY_CREATED) {
    if (MH_RemoveHook(request.target) != MH_OK) return false;
    status = MH_CreateHook(request.target, request.detour, request.original);
  }
  return status == MH_OK;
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
  if (!hooks_.empty() || requests.empty() || HasTwice(requests)) return false;

  const MH_STATUS started = MH_Initialize();
  if (started != MH_OK && started != MH_ERROR_ALREADY_INITIALIZED) return false;

  size_t created = 0;
  while (created < requests.size() && Create(requests[created])) ++created;

  bool ok = created == requests.size();
  for (const HookRequest& request : requests) {
    if (ok) ok = MH_QueueEnableHook(request.target) == MH_OK;
  }
  if (ok) ok = MH_ApplyQueued() == MH_OK;

  if (!ok) {
    // MH_RemoveHook also switches a hook off if it was already on.
    for (size_t i = 0; i < created; ++i) MH_RemoveHook(requests[i].target);
    return false;
  }

  for (const HookRequest& request : requests) {
    hooks_.push_back({request.target, ReadPatch(request.target)});
  }
  return true;
}

bool HookSet::Intact() const {
  for (const Hook& hook : hooks_) {
    if (ReadPatch(hook.target) != hook.written) return false;
  }
  return true;
}

void HookSet::Remove() {
  // Only switch the hooks off. Freeing them would pull the original pointers out from under a
  // thread that is still inside a detour.
  for (const Hook& hook : hooks_) {
    if (ReadPatch(hook.target) == hook.written) MH_DisableHook(hook.target);
  }
  hooks_.clear();
}

}  // namespace remuda
