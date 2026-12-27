# 公共协议

从游戏根目录调用。第三方应使用绝对路径异步启动，等待更新器返回会阻碍游戏退出。

```cmd
VPKUpdater\Updater.exe
VPKUpdater\Updater.exe --auto
VPKUpdater\Updater.exe --auto --game-pid 1234 --wait-pid 5678
```

无参数进入管理界面。自动模式扫描全部项目，可传游戏 PID 和多个额外等待 PID。并发调用退出时不合并参数，必等的桥请登记在 waitFor 中。

读取 left4dead2/addons/workshop/数字ID.vpk。文件内容采用 ZIP 存储或 Deflate。单条目最大 256 MiB。CRC32 自动检查。可选 checksum 指向最多 4 MiB 的文本清单，每行由 64 个十六进制 SHA-256 字符、两个空格、ZIP 内相对路径组成。覆盖所有映射源文件。同包摘要不能认证来源，请仅使用可信配置与包。

按 PE 固定文件版本四段数字比较。addonVersion 模式读取根部 addoninfo.txt 中 AddonInfo 的 addonVersion，最多 64 KiB。版本允许一至四段 0–65535 的数字，尾段补零。只提示较高版本，暂存主文件的 PE 版本必须与提示一致。

退出码 0 正常结束或用户跳过，1 已有实例，2 启动参数或布局错误，3 配置、检查或准备失败，4 安装失败且已回滚，5 恢复未完成或事务异常。
