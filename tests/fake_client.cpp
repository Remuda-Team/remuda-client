// Stands in for the client, so that tests can reach every answer the launcher must understand.
// A file called answer.txt beside it holds the log to write, or how to make the program end.
#include <windows.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace {

std::filesystem::path folder;
std::string answer;

DWORD WINAPI Answer(void*) {
  if (answer == "end after loading") TerminateProcess(GetCurrentProcess(), 9);
  const std::wstring pid = std::to_wstring(GetCurrentProcessId());
  if (answer != "no log") {
    std::filesystem::create_directories(folder / L"logs");
    std::ofstream(folder / L"logs" / (L"client-" + pid + L".log")) << answer;
  }
  // Kept open for as long as the program runs, like the real one.
  CreateEventW(nullptr, TRUE, TRUE, (L"Local\\RemudaReady-" + pid).c_str());
  return 0;
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID) {
  if (reason != DLL_PROCESS_ATTACH) return TRUE;
  std::wstring path(32768, L'\0');
  path.resize(GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size())));
  folder = std::filesystem::path(path).parent_path();
  std::ifstream file(folder / L"answer.txt", std::ios::binary);
  answer.assign(std::istreambuf_iterator<char>(file), {});
  if (answer == "end while loading") TerminateProcess(GetCurrentProcess(), 9);
  if (HANDLE thread = CreateThread(nullptr, 0, Answer, nullptr, 0, nullptr)) CloseHandle(thread);
  return TRUE;
}
