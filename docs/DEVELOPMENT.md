# 第三方接入指南

下面用一个工坊包同时更新 `MyPlugin.dll` 和 `LDB.exe`。示例文件名、版本及 ID 均可替换。只发布一个项目时，省略另一个项目的配置和包内文件即可。

## 1. 首次安装

由安装程序或用户部署旧版主文件、共享的 `VPKUpdater/Updater.exe` 和每个项目自己的配置。配置文件名决定偏好归属，请选稳定且唯一的名字。卸载时只移除自己的配置和程序，保留其他项目共用的更新器与偏好。

`VPKUpdater/config/MyPlugin.json`

```json
{
  "name": "MyPlugin",
  "workshopId": "1234567890",
  "files": [
    {"source": "plugins/MyPlugin.dll", "target": "bin/neko/plugins/MyPlugin.dll"}
  ]
}
```

`VPKUpdater/config/LDB.json`

```json
{
  "name": "LDB",
  "workshopId": "1234567890",
  "files": [
    {"source": "bridge/LDB.exe", "target": "LDB.exe"}
  ],
  "waitFor": ["LDB.exe"]
}
```

`source` 相对压缩包根目录，`target` 和 `waitFor` 相对游戏根目录。两个项目可以有不同版本，目标文件不能重叠。按实际安装路径填写桥程序的位置。默认读取 PE 资源的 `FILEVERSION`，无需在本地留下版本文本。其他版本来源见[配置参考](CONFIGURATION.md)。

## 2. 准备工坊包

在独立的工作目录准备新版文件。下例从工作目录执行，`payload` 只用于组织文件，不应成为 ZIP 内的顶层目录。

```text
payload/
├── plugins/MyPlugin.dll
└── bridge/LDB.exe
```

```powershell
python -c "from pathlib import Path; from zipfile import ZipFile, ZIP_DEFLATED; p=Path('payload'); z=ZipFile('1234567890.vpk','w',ZIP_DEFLATED); [z.write(f,f.relative_to(p).as_posix()) for f in p.rglob('*') if f.is_file()]; z.close()"
python -m zipfile -l 1234567890.vpk
python -m zipfile -t 1234567890.vpk
```

列表应包含 `plugins/MyPlugin.dll` 和 `bridge/LDB.exe`，大小写与 JSON 一致。使用 ZIP 的存储或 Deflate 压缩方式，单条目上限 256 MiB。需要 `addonVersion`、更新日志或摘要清单时，将对应文件加入 `payload` 后重新打包。

上述命令只生成本地测试包。发布者负责通过工坊分发文件，Steam 负责下载。发布后核对实际落盘的 `left4dead2/addons/workshop/<ID>.vpk` 能按 ZIP 读取。请勿在真实工坊目录直接生成测试文件。

## 3. 选择唤醒方

- **L4N**　安装 [VPKUpdaterLauncher.dll](../examples/l4n/README.md) 即可。它只负责择机启动更新器，插件本身无需项目 JSON。
- **LDB 或其他 EXE**　在自身判断适合检查时异步启动更新器。传入真实游戏 PID，桥的 PID 可以额外传入。桥需要等待自身退出时，务必像示例一样填写 `waitFor`。
- **手动**　无参数启动管理窗口，适合调试和补查。没有自动唤醒方也能使用。

以下 C++17 示例供 Windows 桥程序调用。`root` 是游戏根目录的绝对路径，`gamePid` 是游戏进程 ID。调用成功只表示子进程已创建。

```cpp
#include <windows.h>
#include <filesystem>
#include <string>

bool LaunchUpdater(const std::filesystem::path& root, DWORD gamePid) {
    if (!root.is_absolute() || !gamePid) return false;
    const auto exe = root / L"VPKUpdater" / L"Updater.exe";
    auto cmd = L"\"" + exe.wstring() + L"\" --auto --game-pid " +
               std::to_wstring(gamePid) + L" --wait-pid " +
               std::to_wstring(GetCurrentProcessId());
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE,
                        0, nullptr, root.c_str(), &si, &pi)) return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}
```

不要同步等待更新器退出，否则桥与更新器可能互相等待。L4N 插件若在游戏进程内运行，直接传游戏 PID 即可。并发唤醒不会合并参数，详见[公共协议](PROTOCOL.md)。

## 4. 本地验收

1. 在独立测试目录中使用演示包的模拟 `left4dead2.exe` 和更新器。移走演示配置，部署上述两个项目的旧版二进制及 JSON，将测试包放入对应的工坊路径。
2. 手动检查两个版本差异，只勾选 DLL 更新。重新打开，确认 EXE 仍可单独更新。
3. 运行模拟游戏并确认更新。验证游戏退出前目标文件不变，退出后更新生效。实际桥的等待行为需在对应进程运行时验证。
4. 在真实环境验证启动回调、工坊实际下载内容、游戏与桥退出顺序。自动模式没有提示时，先手动检查“缺少工坊包”、主文件、版本和禁用状态。

## 构建更新器

从仓库根目录使用 Visual Studio 2022、Windows SDK、CMake 3.20+ 和 Python 3。首次配置需要联网获取固定摘要的 miniz 和 nlohmann/json。

```powershell
cmake -S . -B build -A Win32
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
python tests/windows.py build/Release/Updater.exe build/Release/fixture.exe demo
```

最后一行生成独立演示目录。Linux 下省略 `-A Win32` 可构建并运行核心测试。L4N 插件使用[独立构建命令](../examples/l4n/README.md)。
