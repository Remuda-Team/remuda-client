// A small program with a window. It stands in for the game in the launcher tests.
// dummy_game.exe [--no-window] [--exit-after-ms <n>]
#include <windows.h>

#include <cwchar>

int wmain(int argc, wchar_t** argv) {
  bool window = true;
  DWORD life = 30'000;  // never stays behind after a failed test
  for (int i = 1; i < argc; ++i) {
    if (!std::wcscmp(argv[i], L"--no-window")) window = false;
    if (!std::wcscmp(argv[i], L"--exit-after-ms") && i + 1 < argc) life = std::wcstoul(argv[++i], nullptr, 10);
  }
  if (window) {
    CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"dummy", WS_POPUP | WS_VISIBLE, -2000, -2000, 50, 50, nullptr,
                    nullptr, nullptr, nullptr);
  }
  SetTimer(nullptr, 0, life, nullptr);
  for (MSG message; GetMessageW(&message, nullptr, 0, 0) > 0;) {
    if (message.message == WM_TIMER && !message.hwnd) break;
    DispatchMessageW(&message);
  }
  return 0;
}
