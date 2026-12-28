#include "vendor/l4n_plugin.h"
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;
int wmain(int argc, wchar_t **argv) {
  if (argc > 1) {
    if (argc != 4 || std::wstring(argv[1]) != L"--auto" ||
        std::wstring(argv[2]) != L"--game-pid")
      return 1;
    std::ofstream("received", std::ios::app) << std::stoul(argv[3]) << '\n';
    return 0;
  }
  const auto host = fs::absolute(argv[0]);
  const auto root = host.parent_path();
  auto workshop = root / "left4dead2/addons/workshop";
  fs::create_directories(workshop);
  fs::create_directories(root / "VPKUpdater");
  fs::copy_file(host, root / "VPKUpdater/Updater.exe", fs::copy_options::overwrite_existing);
  fs::remove(root / "received");
  fs::remove(workshop / "extra.txt");
  std::ofstream(workshop / "123.vpk") << "fixture";
  auto dll = LoadLibraryW((root / "VPKUpdaterLauncher.dll").c_str());
  if (!dll) return 2;
  auto get = reinterpret_cast<GetL4NPluginInstanceFunc>(
      GetProcAddress(dll, "GetL4NPluginInstance"));
  if (!get || get()->GetInterfaceVersion() != 2) return 3;
  if (std::string(get()->GetName()) != "VPKUpdaterLauncher") return 6;
  get()->OnGameLaunch();
  get()->OnGameLaunch();
  FreeLibrary(dll);
  Sleep(4000);
  std::ofstream(workshop / "extra.txt") << "change count";
  Sleep(8000);
  if (fs::exists(root / "received")) return 4;
  for (int i = 0; i < 100 && !fs::exists(root / "received"); ++i)
    Sleep(100);
  Sleep(1500);
  std::ifstream log(root / "received");
  DWORD pid, duplicate;
  if (!(log >> pid) || pid != GetCurrentProcessId() || log >> duplicate)
    return 5;
  return 0;
}
