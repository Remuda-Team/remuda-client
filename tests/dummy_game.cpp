// Stands in for the game: shows a window and runs until it is closed.
//   --title <text>  --exit-after-ms <n>  --window-after-ms <n>  --load <dll> (may be repeated)
//   --splash-ms <n> shows another window first, for that long  --size <n> width and height
// Its windows are off the screen, so they do not get in the way.
#include <windows.h>

#include <shellapi.h>

#include <string>

namespace {
LRESULT CALLBACK OnMessage(HWND window, UINT message, WPARAM w, LPARAM l) {
  if (message == WM_DESTROY) PostQuitMessage(0);
  return DefWindowProcW(window, message, w, l);
}
HWND Open(HINSTANCE instance, const std::wstring& title, int size) {
  HWND window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"RemudaDummyGame",
                                title.c_str(), WS_POPUP, -5000, -5000, size, size, nullptr,
                                nullptr, instance, nullptr);
  if (window) ShowWindow(window, SW_SHOWNOACTIVATE);
  return window;
}
}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
  std::wstring title = L"Remuda dummy game";
  DWORD exitAfter = 0;
  DWORD windowAfter = 0;
  DWORD splash = 0;
  int size = 800;
  int argc = 0;
  wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  for (int i = 1; i + 1 < argc; i += 2) {
    const std::wstring name = argv[i];
    if (name == L"--title") title = argv[i + 1];
    if (name == L"--exit-after-ms") exitAfter = std::stoul(argv[i + 1]);
    if (name == L"--window-after-ms") windowAfter = std::stoul(argv[i + 1]);
    if (name == L"--splash-ms") splash = std::stoul(argv[i + 1]);
    if (name == L"--size") size = std::stoi(argv[i + 1]);
    if (name == L"--load" && !LoadLibraryW(argv[i + 1])) return 3;
  }
  WNDCLASSW type{};
  type.lpfnWndProc = OnMessage;
  type.hInstance = instance;
  type.lpszClassName = L"RemudaDummyGame";
  RegisterClassW(&type);
  if (splash != 0) {
    HWND first = Open(instance, L"Starting", size);
    Sleep(splash);
    SetWindowLongPtrW(first, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(DefWindowProcW));
    DestroyWindow(first);
  }
  Sleep(windowAfter);
  HWND window = Open(instance, title, size);
  if (!window) return 4;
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
