# VPKUpdaterLauncher.dll · L4N 唤醒插件

[下载构建产物](https://github.com/yeyunyyds/L4D2VPKUpdater/actions/workflows/build.yml?query=branch%3Amain) · [更新器安装](../../README.md) · [第三方接入](../../docs/DEVELOPMENT.md)

升级时请先关闭游戏，移除旧版 `L4NWake.dll`，再安装 `VPKUpdaterLauncher.dll`。只保留一个启动插件。

适用于 32 位 L4N 接口 v2。无需 PluginCore。将 VPKUpdaterLauncher.dll 放入已有的 L4N 安装目录，游戏根目录布局如下。

```text
left4dead2.exe
bin/neko/plugins/VPKUpdaterLauncher.dll
VPKUpdater/Updater.exe
VPKUpdater/config/项目名.json
left4dead2/addons/workshop/数字ID.vpk
```

唤醒插件本身不需要配置。每个待更新项目仍需按 [配置说明](../../docs/CONFIGURATION.md) 提供 JSON。必须等待退出的桥请在对应项目中登记 waitFor。

OnGameLaunch 首次调用时启动临时线程。每 2 秒统计 workshop 顶层普通文件数，目录非空且连续 10 秒数量稳定后，用游戏根目录作为工作目录异步执行以下命令。PID 取自当前游戏进程。

```text
VPKUpdater\Updater.exe --auto --game-pid <PID>
```

目录为空、读取失败或计数变化时重置稳定计时。120 秒超时后结束检查。缺少更新器时直接返回。计数仅用于估计启动时机，无法保证 Steam 同步完成。没有更新时看不到窗口。已由其他插件负责唤醒时可省略此 DLL。

## 构建与验证

从仓库根目录使用 Visual Studio 2022 和 CMake。

```powershell
cmake -S examples/l4n -B wake -A Win32
cmake --build wake --config Release
ctest --test-dir wake -C Release --output-on-failure
```

仅复制 wake/Release/VPKUpdaterLauncher.dll。测试在构建目录生成模拟游戏及模拟更新器，请勿将构建目录设为实际游戏目录。GitHub Actions 的 VPKUpdaterLauncher-Win32 产物仅包含插件。

接口来自 [Sisurtic/L4N-Plugins](https://github.com/Sisurtic/L4N-Plugins/blob/a0659bb5fbf2a690fec105342389611d6b7b26b3/include/l4n_plugin.h)，使用 [MIT 许可](vendor/LICENSE)。

启动插件原创代码采用[项目 MIT 许可](../../LICENSE)。独立构建时请保留仓库根目录的许可文件、第三方声明、`licenses.cmake` 和 `licenses.rc.in`。
