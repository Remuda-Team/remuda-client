#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace remuda {

// Process IDs of every running program with this file name.
std::vector<uint32_t> FindProcesses(std::wstring_view exeName);

// Full path of a running program, or nothing if it ended or cannot be asked.
std::optional<std::filesystem::path> ProgramPath(uint32_t pid);

// Waits until one main window has stayed visible for `steady`: not a dialog of another window, and
// at least 320 by 240. Returns its title and class, or nothing if the program ends or `timeout`
// passes first.
std::optional<std::wstring> WaitForMainWindow(uint32_t pid, std::chrono::milliseconds timeout,
                                              std::chrono::milliseconds steady);

// File names of other mods and mod loaders in the game folder.
std::vector<std::wstring> OtherMods(const std::filesystem::path& gameFolder);

enum class LoadResult { Loaded, AlreadyLoaded, AccessDenied, ProcessEnded, TimedOut, Failed };

// Loads the client library into a running program.
LoadResult LoadClient(uint32_t pid, const std::filesystem::path& dll);

enum class ClientAnswer { Started, WrongVersion, HooksChanged, Failed, NoLog, ProcessEnded, NoAnswer };

// Waits for a loaded client to say whether it started.
ClientAnswer WaitForClient(uint32_t pid, const std::filesystem::path& dll,
                           std::chrono::milliseconds timeout);

// Asks a loaded client to take its hooks out. False if no client is loaded.
bool StopClient(uint32_t pid);

// Asks a loaded client to host a session. False if no client is loaded.
bool AskToHost(uint32_t pid);

}  // namespace remuda
