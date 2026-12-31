// Stands in for the game: shows a window and runs until it is closed.
//   --title <text>  --exit-after-ms <n>  --window-after-ms <n>  --load <dll> (may be repeated)
#include <windows.h>

#include <shellapi.h>

#include <string>

namespace {
LRESULT CALLBACK OnMessage(HWND window, UINT message, WPARAM w, LPARAM l) {
  if (message == WM_DESTROY) PostQuitMessage(0);
  return DefWindowProcW(window, message, w, l);
}
}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
  std::wstring title = L"Remuda dummy game";
  DWORD exitAfter = 0;
  DWORD windowAfter = 0;
  int argc = 0;
  wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  for (int i = 1; i + 1 < argc; i += 2) {
    const std::wstring name = argv[i];
    if (name == L"--title") title = argv[i + 1];
    if (name == L"--exit-after-ms") exitAfter = std::stoul(argv[i + 1]);
    if (name == L"--window-after-ms") windowAfter = std::stoul(argv[i + 1]);
    if (name == L"--load" && !LoadLibraryW(argv[i + 1])) return 3;
  }
  Sleep(windowAfter);

  WNDCLASSW type{};
  type.lpfnWndProc = OnMessage;
  type.hInstance = instance;
  type.lpszClassName = L"RemudaDummyGame";
  RegisterClassW(&type);
  HWND window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, type.lpszClassName,
                                title.c_str(), WS_POPUP, 0, 0, 8, 8, nullptr, nullptr, instance,
                                nullptr);
  if (!window) return 4;
  ShowWindow(window, SW_SHOWNOACTIVATE);
  if (exitAfter != 0) SetTimer(window, 1, exitAfter, [](HWND w, UINT, UINT_PTR, DWORD) {
    DestroyWindow(w);
  });

  MSG message;
  while (GetMessageW(&message, nullptr, 0, 0) > 0) {
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }
  return 0;
}
