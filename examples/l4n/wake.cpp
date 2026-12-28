#include "vendor/l4n_plugin.h"
#include <windows.h>
#include <filesystem>
#include <string>

namespace {
namespace fs = std::filesystem;
LONG started = 0;

void launch(const fs::path &root) {
  const auto exe = root / L"VPKUpdater" / L"Updater.exe";
  if (!fs::is_regular_file(exe))
    return;
  auto args = L"\"" + exe.wstring() + L"\" --auto --game-pid " +
              std::to_wstring(GetCurrentProcessId());
  STARTUPINFOW startup{sizeof(startup)};
  PROCESS_INFORMATION child{};
  if (CreateProcessW(exe.c_str(), args.data(), nullptr, nullptr, FALSE, 0,
                     nullptr, root.c_str(), &startup, &child)) {
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
  } else {
    OutputDebugStringW(L"[VPKUpdaterLauncher] Cannot start Updater.exe\n");
  }
}

void watch() {
  std::wstring path(32768, L'\0');
  auto length = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
  if (!length || length >= path.size())
    return;
  path.resize(length);
  const fs::path game(path);
  if (_wcsicmp(game.filename().c_str(), L"left4dead2.exe"))
    return;
  const auto root = game.parent_path();
  if (!fs::is_regular_file(root / L"VPKUpdater" / L"Updater.exe"))
    return;
  const auto workshop = root / L"left4dead2" / L"addons" / L"workshop";
  const auto deadline = GetTickCount64() + 120000;
  ULONGLONG stableSince = 0;
  size_t last = 0;
  while (GetTickCount64() < deadline) {
    size_t count = 0;
    try {
      for (const auto &entry : fs::directory_iterator(workshop))
        if (entry.is_regular_file())
          ++count;
    } catch (const fs::filesystem_error &) {
      count = 0; // A partial enumeration cannot establish stability.
    }
    const auto now = GetTickCount64();
    if (now >= deadline)
      return;
    if (!count || count != last) {
      last = count;
      stableSince = now;
    } else if (now - stableSince >= 10000) {
      launch(root);
      return;
    }
    Sleep(2000);
  }
}

DWORD WINAPI worker(void *module) {
  try {
    watch();
  } catch (...) {
    OutputDebugStringW(L"[VPKUpdaterLauncher] Workshop check stopped\n");
  }
  FreeLibraryAndExitThread(static_cast<HMODULE>(module), 0);
}

class Wake final : public IL4NPlugin {
public:
  const char *GetName() override { return "VPKUpdaterLauncher"; }
  const char *GetVersion() override { return "1.0"; }
  void OnGameLaunch() override {
    if (InterlockedExchange(&started, 1))
      return;
    // Keep the DLL mapped until the worker has finished, even on host unload.
    HMODULE self{};
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                           reinterpret_cast<LPCWSTR>(&started), &self)) {
      HANDLE thread = CreateThread(nullptr, 0, worker, self, 0, nullptr);
      if (thread) {
        CloseHandle(thread);
        return;
      }
      FreeLibrary(self);
    }
    InterlockedExchange(&started, 0);
  }
};
} // namespace

extern "C" __declspec(dllexport) IL4NPlugin *GetL4NPluginInstance() {
  static Wake plugin;
  return &plugin;
}
