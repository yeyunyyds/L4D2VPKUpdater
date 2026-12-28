# L4D2VPKUpdater

Windows 下的 Left 4 Dead 2 本地更新器。它从 Steam 已下载的工坊包中查找 L4N 插件、LDB 等程序的新版本。你确认后，更新器会等游戏和配置指定的程序退出，再替换文件。检查结束后进程退出，无需后台服务。

[下载构建产物](https://github.com/yeyunyyds/L4D2VPKUpdater/actions/workflows/build.yml?query=branch%3Amain) · [开发者接入](docs/DEVELOPMENT.md) · [配置参考](docs/CONFIGURATION.md) · [L4N 唤醒插件](examples/l4n/README.md)

## 安装

打开上方构建页面，选择 `main` 最近一次成功的运行，在 **Artifacts** 下载所需压缩包。下载可能需要登录 GitHub。

| 构建产物 | 适用场景 | 复制到游戏目录的文件 |
| --- | --- | --- |
| `Updater-Win32-demo` | 手动检查或由其他程序唤醒 | 只取 `VPKUpdater/Updater.exe` |
| `VPKUpdaterLauncher-Win32` | 已有 32 位 L4N，希望随游戏启动检查 | 将 `VPKUpdaterLauncher.dll` 放入 `bin/neko/plugins/` |

> **不要把演示包整体解压到游戏目录。** 其中的 `left4dead2.exe` 和 `bridge.exe` 是测试程序。若装过旧版 `L4NWake.dll`，请在游戏关闭时移除旧文件，只保留新插件。

1. 找到包含 `left4dead2.exe` 的游戏根目录，按下图放置文件。所有项目共用一份更新器。
2. 首次安装插件或程序时，将作者提供的项目 JSON 放进 `VPKUpdater/config/`，并订阅对应工坊项目。更新器只更新已安装的项目。
3. 等 Steam 下载完成后，双击 `Updater.exe` 确认项目名和版本。已有 LDB 或其他唤醒方时可省略启动插件。

```text
Left 4 Dead 2/
├── left4dead2.exe
├── VPKUpdater/
│   ├── Updater.exe
│   └── config/
│       └── MyPlugin.json
├── bin/neko/plugins/VPKUpdaterLauncher.dll   （可选）
└── left4dead2/addons/workshop/1234567890.vpk
```

**仅使用可信作者的配置和更新包。** 更新器读取扩展名为 `.vpk` 的 ZIP 包，普通 Valve VPK 无法直接使用。配置决定哪些游戏目录文件会被覆盖。同包 SHA-256 清单可检查内容一致性，无法认证发布者身份。

## 日常使用

- **自动检查**　发现更新时窗口默认不抢焦点，任务栏会闪烁。可选择“下次再说”、忽略某个版本，或点“确认更新”后正常退出游戏和桥。
- **手动管理**　按项目名、配置名或 Workshop ID 搜索。左侧勾选决定本次安装哪些项目，右侧开关控制该项目是否检查更新。全选和安装只作用于当前筛选结果，包含滚动区域内的项目。行末菜单可查看日志或恢复提醒。
- **安装结果**　全部成功后静默退出。失败时可重试，已成功的项目不会重复安装。提示工坊包或配置变化时请重新检查。意外中断后再次打开更新器，按提示[恢复安装](docs/ARCHITECTURE.md)。

## 不安装游戏也能试用

将 `Updater-Win32-demo` 解压到独立空目录，双击其中的 `VPKUpdater/Updater.exe`。确认 Bridge 从 1.0 升到 2.0，点击“更新全部”，重新打开应显示“无更新”。如要体验等待流程，在另一份全新演示目录先运行模拟游戏，它会在 60 秒后退出。

## 开发与测试

| 需求 | 文档 |
| --- | --- |
| 接入 DLL 或 EXE、制作工坊包、构建与验收 | [开发者指南](docs/DEVELOPMENT.md) |
| 指定映射、版本来源、校验清单和失败策略 | [项目配置](docs/CONFIGURATION.md) |
| 从 LDB 或第三方进程调用，处理 PID 与退出码 | [公共协议](docs/PROTOCOL.md) |
| 编译独立的 L4N 启动插件 | [插件示例](examples/l4n/README.md) |
| 理解会话去重、偏好与事务恢复 | [运行与恢复](docs/ARCHITECTURE.md) |

CI 使用模拟进程验证安装和唤醒。实际 Steam 分发、L4N 加载以及 LDB 退出时序仍需在游戏中验证。

## 开源许可

本项目的原创代码和文档采用 [MIT License](LICENSE)，包括更新器和 L4N 启动插件。允许商业使用、修改和再分发。分发副本或实质性部分时，请保留版权及许可声明。

第三方组件保留各自的[版权和许可声明](THIRD_PARTY_NOTICES.md)。Windows 构建配置将两份文本分别嵌入 EXE 和 DLL 的 RCDATA 资源 201 和 202，方便单文件分发。
