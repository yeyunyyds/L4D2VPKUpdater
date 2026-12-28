# 第三方配置

首次接入可先看[双项目打包与唤醒示例](DEVELOPMENT.md)。以下各段 JSON 是独立示例。

每个项目在 VPKUpdater/config 下提供一份 UTF-8 JSON。文件名去扩展名并转小写作为唯一标识。多个项目可共享一个 Workshop ID。以下路径与 ID 均为示例。

```json
{
  "name": "LDB",
  "workshopId": "1234567890",
  "version": {"type":"fileVersion","local":"LDB.exe","remote":"release/bridge.exe"},
  "files": [
    {"source":"release/bridge.exe","target":"LDB.exe"},
    {"source":"release/resources/","target":"LDB/resources/"}
  ],
  "waitFor": ["LDB.exe"],
  "checksum": "SHA256SUMS",
  "options": {"rollback":true,"onFailure":"continue"}
}
```

仅 name、workshopId、files 必填。ID 为正十进制字符串。省略 version 时，使用第一条显式 DLL 或 EXE 映射的文件版本。local 必须匹配显式目标。fileVersion 的 remote 可省略，提供时须匹配映射。使用 addonVersion 时只填写 type 和 local。

```json
{
  "name": "MyPlugin",
  "workshopId": "1234567890",
  "files": [{"source":"plugins/MyPlugin.dll","target":"bin/neko/plugins/MyPlugin.dll"}]
}
```

source 与 checksum 相对 ZIP 根目录，target、local、waitFor 相对游戏根目录。目录两端须以 / 结尾，递归覆盖同名文件，保留其他文件。禁止路径越界、链接逃逸、写入 VPKUpdater 和目标重叠。目标名保留波浪号以防短路径别名。

waitFor 追加需要等待的 EXE。默认开启回滚，关闭时失败可能留下部分安装。onFailure 默认 continue，可设 stop 停止后续项目。待恢复事务会阻止继续写入。

## 版本来源

| type | 本地 | 包内 |
| --- | --- | --- |
| `fileVersion`（默认） | DLL 或 EXE 的固定文件版本 | 映射的 DLL 或 EXE |
| `addonVersion` | DLL 或 EXE 的固定文件版本 | 根目录 `addoninfo.txt` 的 `addonVersion` |
| `versionFile` | 显式映射的版本文本 | 映射的版本文本 |

例如使用 `"version": {"type":"addonVersion","local":"LDB.exe"}` 时，包内 LDB.exe 的文件版本也必须与工坊声明的数字版本一致。同包多个程序独立发版时优先使用 `fileVersion`。版本补零、摘要清单和大小限制见[公共协议](PROTOCOL.md)。

## 独立版本文件

当 PE 固定版本无法反映项目版本时，可以使用 versionFile。示例中的 VERSION 仅含一行 2.0.0，升级包中可写 2.0.1。local 必须指向单个显式映射，remote 默认使用对应 source。更新器最后写入 VERSION。手动更换程序时请同步替换 VERSION。

```json
{
  "name": "MyPlugin",
  "workshopId": "1234567890",
  "version": {"type": "versionFile", "local": "plugins/MyPlugin/VERSION"},
  "files": [
    {"source": "MyPlugin.dll", "target": "plugins/MyPlugin.dll"},
    {"source": "VERSION", "target": "plugins/MyPlugin/VERSION"}
  ]
}
```

## 更新日志

可在项目 JSON 顶层增加 `"changelog": "notes.txt"`。值是 ZIP 根目录下的相对路径。点击行末菜单中的“详情与更新日志”时读取 UTF-8 纯文本，上限 1 MiB。日志仅供显示，读取失败不会阻止安装。
