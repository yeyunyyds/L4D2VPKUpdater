#include "platform.hpp"
#include <bcrypt.h>
#include <iomanip>
#include <sstream>
#include <winver.h>
fs::path root, home;
fs::path local(const string &target) {
  auto path = root;
  for (auto part : fs::u8path(pathName(target))) {
    path /= part;
    auto attr = GetFileAttributesW(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) {
      auto error = GetLastError();
      check(error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND,
            "无法访问 " + target);
    } else
      check(!(attr & FILE_ATTRIBUTE_REPARSE_POINT), "拒绝链接 " + target);
  }
  return path;
}
string load(const fs::path &path) {
  std::ifstream in(path, std::ios::binary);
  check(in && fs::file_size(path) <= 4 * 1024 * 1024,
        "无法读取 " + path.u8string());
  return string(std::istreambuf_iterator<char>(in), {});
}
string digest(const fs::path &path) {
  if (!fs::exists(path))
    return "";
  std::ifstream in(path, std::ios::binary);
  check(in.good(), "无法读取 " + path.u8string());
  BCRYPT_HASH_HANDLE hash = nullptr;
  check(BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &hash, nullptr, 0, nullptr,
                         0, 0) == 0,
        "SHA256 初始化失败");
  unsigned char buffer[32768], bytes[32];
  bool ok = true;
  while (in) {
    in.read(reinterpret_cast<char *>(buffer), sizeof buffer);
    if (BCryptHashData(hash, buffer, ULONG(in.gcount()), 0) != 0) {
      ok = false;
      break;
    }
  }
  ok = ok && in.eof() && BCryptFinishHash(hash, bytes, sizeof bytes, 0) == 0;
  BCryptDestroyHash(hash);
  check(ok, "摘要失败 " + path.u8string());
  std::ostringstream out;
  for (auto b : bytes)
    out << std::hex << std::setfill('0') << std::setw(2) << int(b);
  return out.str();
}
static void moveFile(const fs::path &src, const fs::path &dest) {
  check(MoveFileExW(src.c_str(), dest.c_str(),
                    MOVEFILE_WRITE_THROUGH | MOVEFILE_REPLACE_EXISTING),
        "无法替换 " + dest.u8string());
}
void save(const fs::path &path, const string &text) {
  auto temp = path;
  temp += L".tmp";
  fs::remove(temp);
  auto file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                          FILE_ATTRIBUTE_NORMAL, nullptr);
  check(file != INVALID_HANDLE_VALUE, "无法创建 " + temp.u8string());
  DWORD count = 0;
  bool ok = WriteFile(file, text.data(), DWORD(text.size()), &count, nullptr) &&
            count == text.size() && FlushFileBuffers(file);
  CloseHandle(file);
  check(ok, "写入失败 " + temp.u8string());
  moveFile(temp, path);
}
static string pe(const fs::path &file) {
  DWORD unused = 0;
  auto size = GetFileVersionInfoSizeW(file.c_str(), &unused);
  check(size && size <= 16 * 1024 * 1024, "无 PE 版本 " + file.u8string());
  std::vector<char> data(size);
  void *info = nullptr;
  UINT length = 0;
  check(GetFileVersionInfoW(file.c_str(), 0, size, data.data()) &&
            VerQueryValueW(data.data(), L"\\", &info, &length) &&
            length >= sizeof(VS_FIXEDFILEINFO),
        "PE 版本损坏");
  auto &v = *static_cast<VS_FIXEDFILEINFO *>(info);
  check(v.dwSignature == 0xfeef04bd, "版本签名错误");
  return std::to_string(HIWORD(v.dwFileVersionMS)) + "." +
         std::to_string(LOWORD(v.dwFileVersionMS)) + "." +
         std::to_string(HIWORD(v.dwFileVersionLS)) + "." +
         std::to_string(LOWORD(v.dwFileVersionLS));
}
string installedVersion(const fs::path &file, bool text) {
  if (!text)
    return pe(file);
  check(fs::file_size(file) <= 128, "版本文件过大");
  return textVersion(load(file));
}
string remote(Archive &archive, const Config &config) {
  if (config.text)
    return textVersion(archive.read(config.source, 128));
  if (config.addon)
    return addonVersion(archive.read("addoninfo.txt", 65536));
  auto probe = home / "probe.bin";
  save(probe, archive.read(config.source));
  try {
    auto result = pe(probe);
    fs::remove(probe);
    return result;
  } catch (...) {
    fs::remove(probe);
    throw;
  }
}
static fs::path transaction() { return home / "transactions" / "active"; }
static void cleanup() {
  fs::remove(transaction() / "journal.json");
  fs::remove_all(transaction());
  if (fs::is_empty(transaction().parent_path()))
    fs::remove(transaction().parent_path());
}
static void apply(Json &journal, bool undo,
                  const VerifiedPackage &verify = {}) {
  auto dir = transaction();
  auto wait = journal.at("wait").get<std::vector<string>>();
  auto &entries = journal.at("files");
  check(entries.is_array() && !entries.empty(), "事务损坏");
  for (size_t n = 0; n < entries.size(); ++n) {
    auto i = undo ? entries.size() - 1 - n : n;
    auto &e = entries.at(i);
    auto dest = local(e.at("target"));
    auto current = digest(dest);
    string wanted = e.at(undo ? "before" : "after");
    if (current == wanted)
      continue;
    check(current == e.at(undo ? "after" : "before"),
          "外部文件变化 " + dest.u8string());
    check(idle(wait), "进程重新启动");
    if (wanted.empty()) {
      check(digest(local(e.at("target"))) == current, "回滚前文件已变化");
      check(undo && fs::remove(dest), "无法移除新增文件");
      continue;
    }
    auto source = dir / ((undo ? "old" : "new") + std::to_string(i));
    check(digest(source) == wanted, "事务数据损坏");
    fs::create_directories(dest.parent_path());
    auto tmp = dir / "replace";
    fs::remove(tmp);
    fs::copy_file(source, tmp);
    check(digest(tmp) == wanted && digest(local(e.at("target"))) == current,
          "文件已变化");
    check(idle(wait), "进程重新启动");
    if (verify)
      verify();
    check(digest(local(e.at("target"))) == current, "文件已变化");
    moveFile(tmp, dest);
    check(digest(dest) == wanted, "安装校验失败");
  }
  if (!undo)
    check(installedVersion(local(journal.at("main")),
                           journal.value("text", false)) ==
              journal.at("version"),
          "安装版本不一致");
  save(dir / "done", "1");
}
int recover() {
  auto dir = transaction();
  if (!fs::exists(dir))
    return 0;
  auto path = dir / "journal.json";
  if (fs::exists(path) && !fs::exists(dir / "done")) {
    auto journal = parse(load(path));
    bool undo = journal.at("rollback").get<bool>();
    if (!confirm(undo ? "检测到中断的安装，是否在游戏退出后回滚？"
                      : "检测到未完成的安装，是否在游戏退出后继续？"))
      return 5;
    if (!idle(journal.at("wait").get<std::vector<string>>()))
      return 5;
    apply(journal, undo);
  }
  cleanup();
  return 0;
}
int install(const Config &config, const VerifiedPackage &verify,
            const string &expected, const fs::path &configFile,
            const string &originalConfig) {
  auto dir = transaction();
  check(!fs::exists(dir), "有待恢复的事务");
  fs::create_directories(dir);
  Json journal = {{"wait", config.wait}, {"rollback", config.rollback},
                  {"main", config.main}, {"text", config.text},
                  {"version", expected}, {"files", Json::array()}};
  try {
    uintmax_t required = 0;
    std::vector<string> order;
    {
      auto &archive = verify();
      auto sums = config.checksum.empty()
                      ? Files{}
                      : checksums(archive.read(config.checksum, 4 << 20));
      auto files = archive.expand(config);
      for (auto &entry : files)
        if (entry.first != config.main)
          order.push_back(entry.first);
      order.push_back(config.main);
      for (auto &target : order) {
        stage(L"正在准备文件");
        auto source = files.at(target);
        auto staged = dir / ("new" + std::to_string(journal["files"].size()));
        archive.extract(source, staged);
        auto after = digest(staged);
        if (!config.checksum.empty())
          check(sums.count(source) && sums.at(source) == after,
                "SHA256 不匹配 " + source);
        auto dest = local(target);
        auto before = digest(dest);
        if (target == config.main)
          check(!before.empty() &&
                    newer(expected, installedVersion(dest, config.text)) &&
                    installedVersion(staged, config.text) == expected,
                "版本已变化");
        required += fs::file_size(staged);
        journal["files"].push_back(
            {{"target", target}, {"before", before}, {"after", after}});
      }
    }
    if (!idle(config.wait)) {
      cleanup();
      return 0;
    }
    // idle releases package locks during a wait. Reopen and verify before
    // committing.
    verify();
    stage(L"正在检查并备份");
    for (size_t i = 0; i < order.size(); ++i) {
      auto dest = local(order[i]);
      if (!fs::exists(dest))
        continue;
      auto handle = CreateFileW(dest.c_str(), GENERIC_READ | DELETE, 0, nullptr,
                                OPEN_EXISTING, 0, nullptr);
      check(handle != INVALID_HANDLE_VALUE, "文件被占用或不可写 " + order[i]);
      CloseHandle(handle);
      if (config.rollback) {
        auto backup = dir / ("old" + std::to_string(i));
        fs::copy_file(dest, backup);
        check(digest(backup) == journal["files"][i]["before"], "原文件已变化");
      }
    }
    check(fs::space(dir).available >= required, "空间不足");
    check(load(configFile) == originalConfig, "等待期间配置变化");
    auto log = journal.dump();
    check(log.size() <= 4 * 1024 * 1024, "更新文件过多");
    save(dir / "journal.json", log);
  } catch (...) {
    cleanup();
    throw;
  }
  try {
    stage(L"正在安装");
    apply(journal, false, verify);
  } catch (const std::exception &error) {
    if (!config.rollback)
      throw;
    stage(L"正在回滚");
    apply(journal, true);
    cleanup();
    throw RolledBack(string("已回滚 · ") + error.what());
  }
  cleanup();
  return 0;
}
