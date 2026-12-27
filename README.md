# L4D2VPKUpdater

单文件 Windows 更新器，从本地 Workshop 下载目录检查多个已安装项目，用户确认后等游戏与桥自然退出，再替换文件。无后台服务。

## 在 Windows 上试用

1. 在 GitHub Actions 的 Build and test 运行页面下载 Updater-Win32-demo，解压到独立空目录。里面的 left4dead2.exe 和 bridge.exe 是测试替身，整套目录仅供模拟测试。
2. 双击 VPKUpdater/Updater.exe，应显示 Bridge 1.0.0.0 → 2.0.0.0。
3. 点击“退出游戏后更新”。重新打开管理界面，应显示 2.0.0.0 和“无更新”。
4. 如要试等待流程，重新解压到新目录，先运行模拟 left4dead2.exe。它将在 60 秒后自行退出。

## 实际接入

只取 VPKUpdater/Updater.exe，放入游戏根目录下的 VPKUpdater 文件夹。为每个已安装项目提供自己的 config/*.json。真实 Steam 分发与游戏退出时序需实机验证。

- [第三方配置示例](docs/CONFIGURATION.md)
- [命令行与更新包](docs/PROTOCOL.md)
- [运行与恢复](docs/ARCHITECTURE.md)

## 编译

使用 Visual Studio 2022、Windows SDK、CMake 3.20+ 和 Python 3。首次配置会下载固定摘要的 miniz 和 nlohmann/json。

```powershell
cmake -S . -B build -A Win32
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
python tests/windows.py build/Release/Updater.exe build/Release/fixture.exe demo
```

Linux 下省略 -A Win32 即可编译并运行跨平台核心测试。
