#include "core.hpp"
#include <regex>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#include <share.h>
#endif
void check(bool ok, const string &message) {
  if (!ok)
    throw std::runtime_error(message);
}
Json parse(const string &text) {
  std::vector<std::set<string>> keys;
  return Json::parse(text, [&](int, Json::parse_event_t event, Json &data) {
    using E = Json::parse_event_t;
    if (event == E::object_start)
      keys.emplace_back();
    if (event == E::object_end)
      keys.pop_back();
    if (event == E::key)
      check(keys.back().insert(data.get<string>()).second,
            "重复字段 " + data.dump());
    return true;
  });
}
string fold(string s) {
#ifdef _WIN32
  auto w = fs::u8path(s).wstring();
  if (w.empty())
    return {};
  std::wstring out(w.size(), 0);
  check(LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, w.data(),
                      int(w.size()), out.data(), int(out.size()), nullptr,
                      nullptr, 0) == int(w.size()),
        "路径编码错误");
  return fs::path(out).u8string();
#else
  for (char &c : s)
    if (c >= 'A' && c <= 'Z')
      c += 'a' - 'A';
  return s;
#endif
}
string pathName(string s, bool local) {
  check(!s.empty() && s.front() != '/' && s.find("//") == string::npos &&
            s.find_first_of("\\:*?\"<>|") == string::npos,
        "非法路径 " + s);
  for (unsigned char c : s)
    check(c >= 32, "路径含控制字符");
  static const std::regex device(
      "(con|prn|aux|nul|com[0-9]|lpt[0-9]|conin\\$|conout\\$) *");
  std::istringstream parts(s);
  for (string part; std::getline(parts, part, '/');)
    check(!part.empty() && part.back() != '.' && part.back() != ' ' &&
              !std::regex_match(fold(part.substr(0, part.find('.'))), device),
          "非法路径 " + s);
  if (local)
    check(fold(s.substr(0, s.find('/'))) != "vpkupdater" &&
              s.find('~') == string::npos,
          "保留路径 " + s);
  return s;
}
static std::array<unsigned, 4> components(const string &s) {
  std::array<unsigned, 4> result{};
  size_t part = 0;
  bool digit = false;
  for (char c : s) {
    if (c == '.') {
      check(digit && ++part < 4, "版本错误 " + s);
      digit = false;
      continue;
    }
    check(c >= '0' && c <= '9', "版本错误 " + s);
    digit = true;
    result[part] = result[part] * 10 + c - '0';
    check(result[part] <= 65535, "版本越界");
  }
  check(digit, "缺少版本");
  return result;
}
string version(string s) {
  auto v = components(s);
  return std::to_string(v[0]) + "." + std::to_string(v[1]) + "." +
         std::to_string(v[2]) + "." + std::to_string(v[3]);
}
string textVersion(string s) {
  check(s.size() <= 128, "版本文件过大");
  if (s.compare(0, 3, "\xef\xbb\xbf") == 0)
    s.erase(0, 3);
  if (!s.empty() && s.back() == '\n') {
    s.pop_back();
    if (!s.empty() && s.back() == '\r')
      s.pop_back();
  }
  return version(s);
}
bool newer(string a, string b) { return components(a) > components(b); }
string addonVersion(string text) {
  if (text.compare(0, 3, "\xef\xbb\xbf") == 0)
    text.erase(0, 3);
  static const std::regex token(R"kv(//[^\n]*|"([^"]*)"|[{}]|[^\s{}"]+)kv");
  std::vector<string> words;
  for (std::sregex_iterator i(text.begin(), text.end(), token), end; i != end;
       ++i)
    if (i->str().find("//") != 0)
      words.push_back((*i)[1].matched ? i->str(1) : i->str());
  check(words.size() >= 5 && fold(words[0]) == "addoninfo" && words[1] == "{" &&
            words.back() == "}" && words.size() % 2 == 1,
        "addoninfo.txt 格式错误");
  string value;
  for (size_t i = 2; i + 1 < words.size() - 1; i += 2)
    if (fold(words[i]) == "addonversion") {
      check(value.empty(), "重复 addonVersion");
      value = version(words[i + 1]);
    }
  check(!value.empty(), "缺少 addonVersion");
  return value;
}
Files checksums(string text) {
  Files result;
  std::istringstream input(text);
  for (string line; std::getline(input, line);) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    check(line.size() > 66 && line.substr(64, 2) == "  " &&
              line.find_first_not_of("0123456789abcdefABCDEF") == 64,
          "SHA256SUMS 格式错误");
    check(
        result
            .emplace(pathName(line.substr(66), false), fold(line.substr(0, 64)))
            .second,
        "重复摘要");
  }
  return result;
}
static void fields(const Json &obj, std::set<string> allowed) {
  check(obj.is_object(), "需要 JSON 对象");
  for (auto &item : obj.items())
    check(allowed.count(item.key()), "未知字段 " + item.key());
}
static string prefix(string path) {
  return fold(path) + (path.back() == '/' ? "" : "/");
}
bool overlap(const Files &left, const Files &right) {
  for (auto &a : left)
    for (auto &b : right) {
      auto x = prefix(a.first), y = prefix(b.first);
      if (x.find(y) == 0 || y.find(x) == 0)
        return true;
    }
  return false;
}
Config::Config(const Json &j) {
  fields(j, {"name", "workshopId", "version", "files", "waitFor", "checksum",
             "changelog", "options"});
  name = j.at("name").get<string>();
  id = j.at("workshopId").get<string>();
  check(!name.empty() && std::regex_match(id, std::regex("[1-9][0-9]{0,19}")) &&
            std::stoull(id) > 0,
        "名称或 Workshop ID 无效");
  check(j.at("files").is_array(), "files 应为数组");
  for (auto &f : j.at("files")) {
    fields(f, {"source", "target"});
    auto target = pathName(f.at("target")),
         src = pathName(f.at("source"), false);
    check((target.back() == '/') == (src.back() == '/') &&
              !overlap(files, {{target, src}}),
          "映射冲突 " + target);
    files.emplace(target, src);
    auto ext = fold(fs::u8path(target).extension().u8string());
    if (main.empty() && (ext == ".exe" || ext == ".dll"))
      main = target;
  }
  if (j.contains("version")) {
    auto &v = j.at("version");
    fields(v, {"local", "remote", "type"});
    main = v.at("local").get<string>();
    addon = v.at("type") == "addonVersion";
    text = v.at("type") == "versionFile";
    check(text || addon || v.at("type") == "fileVersion", "未知版本类型");
    if (v.contains("remote"))
      check(!addon && v.at("remote") == files.at(main), "remote 与映射不符");
  }
  auto ext = fold(fs::u8path(main).extension().u8string());
  check(files.count(main) && main.back() != '/' &&
            (text || ext == ".exe" || ext == ".dll"),
        "缺少显式版本主文件");
  source = files.at(main);
  if (j.contains("changelog"))
    changelog = pathName(j.at("changelog"), false);
  if (j.contains("checksum"))
    checksum = pathName(j.at("checksum"), false);
  if (j.contains("waitFor"))
    wait = j.at("waitFor").get<std::vector<string>>();
  for (auto &path : wait)
    check(fold(fs::u8path(pathName(path)).extension().u8string()) == ".exe",
          "waitFor 需要 EXE");
  if (j.contains("options")) {
    auto &o = j.at("options");
    fields(o, {"rollback", "onFailure"});
    rollback = o.value("rollback", true);
    auto policy = o.value("onFailure", "continue");
    stop = policy == "stop";
    check(stop || policy == "continue", "非法 onFailure");
  }
}
Archive::Archive(const fs::path &path) {
#ifdef _WIN32
  file = _wfsopen(path.c_str(), L"rb", _SH_DENYWR);
#else
  file = fopen(path.c_str(), "rb");
#endif
  check(file, "无法打开 " + path.u8string());
  if (!mz_zip_reader_init_cfile(&zip, file, 0, 0)) {
    fclose(file);
    throw std::runtime_error("无效 ZIP");
  }
  try {
    for (unsigned i = 0; i < mz_zip_reader_get_num_files(&zip); ++i) {
      mz_zip_archive_file_stat stat{};
      check(mz_zip_reader_file_stat(&zip, i, &stat) && stat.m_is_supported &&
                !stat.m_is_encrypted &&
                ((stat.m_external_attr >> 16) & 0170000) != 0120000,
            "不支持的 ZIP 条目");
      string name = pathName(stat.m_filename, false);
      check(mz_zip_reader_get_filename(&zip, i, nullptr, 0) ==
                    name.size() + 1 &&
                index.emplace(name, i).second,
            "归档名称重复或截断");
    }
  } catch (...) {
    mz_zip_reader_end(&zip);
    fclose(file);
    throw;
  }
}
Archive::~Archive() {
  mz_zip_reader_end(&zip);
  fclose(file);
}
string Archive::read(const string &name, size_t limit) {
  check(index.count(name), "缺少 " + name);
  auto i = index.at(name);
  mz_zip_archive_file_stat stat{};
  check(mz_zip_reader_file_stat(&zip, i, &stat) && !stat.m_is_directory &&
            stat.m_uncomp_size <= limit,
        "条目过大或无效 " + name);
  string bytes(size_t(stat.m_uncomp_size), 0);
  check(mz_zip_reader_extract_to_mem(&zip, i, bytes.data(), bytes.size(), 0) &&
            mz_crc32(0, (const unsigned char *)bytes.data(), bytes.size()) ==
                stat.m_crc32,
        "CRC32 错误 " + name);
  return bytes;
}
void Archive::extract(const string &name, const fs::path &dest) {
  auto i = index.at(name);
  mz_zip_archive_file_stat stat{};
  check(mz_zip_reader_file_stat(&zip, i, &stat) && !stat.m_is_directory &&
            stat.m_uncomp_size <= (256u << 20),
        "条目过大或无效 " + name);
#ifdef _WIN32
  auto out = _wfopen(dest.c_str(), L"wbx");
#else
  auto out = fopen(dest.c_str(), "wbx");
#endif
  check(out, "无法创建暂存文件 " + name);
  bool ok = mz_zip_reader_extract_to_cfile(&zip, i, out, 0);
  check(fclose(out) == 0 && ok && fs::file_size(dest) == stat.m_uncomp_size,
        "提取或 CRC 校验失败 " + name);
}
Files Archive::expand(const Config &config) const {
  Files result;
  std::set<string> paths;
  for (auto &[target, src] : config.files) {
    auto before = result.size();
    for (auto it = index.lower_bound(src); it != index.end(); ++it) {
      auto &name = it->first;
      if (src.back() == '/' ? name.compare(0, src.size(), src) != 0
                            : name != src)
        break;
      if (name.back() == '/')
        continue;
      auto dest = pathName(target + name.substr(src.size()));
      auto key = fold(dest);
      auto child = paths.lower_bound(key + "/");
      check((child == paths.end() || child->find(key + "/") != 0) &&
                paths.insert(key).second,
            "目标冲突 " + dest);
      for (auto pos = key.find('/'); pos != string::npos;
           pos = key.find('/', pos + 1))
        check(!paths.count(key.substr(0, pos)), "目录冲突 " + dest);
      result.emplace(dest, name);
    }
    check(result.size() > before, "缺少 " + src);
  }
  return result;
}
