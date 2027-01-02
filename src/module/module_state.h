#pragma once

#include <atomic>
#include <cstdint>

namespace remuda {

enum class ModuleStatus : std::uint32_t { Starting = 0, Running, RefusedBuild, Refused, Stopped, HookChanged };

// How far the start of the world is. The launcher shows it on the loading screen.
enum class StartStage : std::uint32_t { None = 0, Intro, World, Session, InWorld, Failed };

// Why the start failed.
enum class StartProblem : std::uint32_t { None = 0, World, ServerNoAnswer, ServerFull, ServerVersion, ServerName, ServerLost };

// What the module tells the launcher. It is in shared memory with the name Local\RemudaState-<pid>.
struct ModuleState {
  std::atomic<ModuleStatus> status;
  std::atomic<std::uint32_t> saves_guarded;  // 1 while the save guard stops each save
  std::atomic<StartStage> stage;
  std::atomic<StartProblem> problem;  // correct when the stage is Failed
};
static_assert(std::atomic<ModuleStatus>::is_always_lock_free);

// For the module. The memory stays until the process ends. Null if Windows refuses it.
ModuleState* CreateModuleState(std::uint32_t process_id);

// For the launcher.
struct ModuleReport {
  bool known = false;  // false: no module made its state yet
  ModuleStatus status = ModuleStatus::Starting;
  bool saves_guarded = false;
  StartStage stage = StartStage::None;
  StartProblem problem = StartProblem::None;
};
ModuleReport ReadModuleState(std::uint32_t process_id);

}  // namespace remuda
