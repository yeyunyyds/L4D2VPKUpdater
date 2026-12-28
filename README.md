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

## 项目管理

自动弹窗仅显示可更新项目，默认不抢焦点，通过任务栏闪烁提示。取消勾选即可留到下次，行末菜单可单独忽略当前版本、查看详情与更新日志、打开工坊页面。点“确认更新”后等待游戏自然退出。

批量安装耗时超过 350 毫秒时，在下一次进度刷新时显示当前项目和阶段。全部成功后静默退出。部分失败时可查看原因并重试失败项目，已成功的项目不会重复安装。若工坊包或配置发生变化，请重新检查更新。若存在未完成的安装事务，请重新打开更新器并按提示恢复。

双击打开管理窗口。窗口位置和尺寸保存在 preferences.json 中。鼠标悬停可查看安装路径、勾选框和开关的用途。按名称、配置名或 Workshop ID 搜索，或按状态筛选。全选和安装仅作用于筛选结果中的可更新项目，包括需要滚动才能看到的项目。清空搜索可显示其他项目并恢复它们的勾选状态。右侧开关控制单个项目的自动检查。“已忽略”项目可通过行末菜单恢复提醒。缺失文件及配置错误请在管理窗口查看。

[L4N 唤醒插件示例及安装说明](examples/l4n/README.md)
