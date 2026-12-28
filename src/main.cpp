#include "platform.hpp"
#include "feedback.hpp"
#include "projects.hpp"
#include <algorithm>
#include <memory>
#include <shellapi.h>
#include <tlhelp32.h>
using Handle = std::unique_ptr<void, decltype(&CloseHandle)>;
static std::vector<Handle> extra;
static bool automatic = false, cancelled = false;
static std::wstring pending;
static string session;
static int status = 0;
static ui::Progress *activeProgress = nullptr;
static std::map<string, std::unique_ptr<Archive>> packages;
void stage(const wchar_t *label) {
  if (activeProgress)
    activeProgress->update(label);
}
static void report(const string &message) {
  ui::Notice{L"更新遇到问题", wide(message), L""}.show();
}
bool confirm(const string &message) {
  return ui::Notice{L"请确认操作", wide(message), L"确认"}.show();
}
static string identify(HANDLE process) {
  FILETIME created, exit, kernel, user;
  check(GetProcessTimes(process, &created, &exit, &kernel, &user),
        "进程时间读取失败");
  return std::to_string(GetProcessId(process)) + "-" +
         std::to_string(created.dwHighDateTime) + "-" +
         std::to_string(created.dwLowDateTime);
}
static fs::path image(HANDLE process) {
  wchar_t name[32768];
  DWORD n = 32768;
  check(QueryFullProcessImageNameW(process, 0, name, &n), "进程路径读取失败");
  return fs::path(name);
}
static bool busy(const std::vector<string> &wait, bool discover = false) {
  bool running = false;
  for (auto &h : extra)
    if (WaitForSingleObject(h.get(), 0) != WAIT_OBJECT_0)
      running = true;
  auto paths = wait;
  paths.push_back("left4dead2.exe");
  Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0), CloseHandle);
  PROCESSENTRY32W entry{};
  entry.dwSize = sizeof entry;
  check(snapshot.get() != INVALID_HANDLE_VALUE &&
            Process32FirstW(snapshot.get(), &entry),
        "无法枚举进程");
  do {
    for (auto &path : paths) {
      if (_wcsicmp(entry.szExeFile, fs::u8path(path).filename().c_str()))
        continue;
      Handle process(
          OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE,
                      entry.th32ProcessID),
          CloseHandle);
      if (!process && GetLastError() == ERROR_INVALID_PARAMETER)
        continue;
      check(bool(process), "无法确认进程 " + path);
      try {
        if (!fs::equivalent(image(process.get()), local(path)))
          continue;
      } catch (const std::exception &) {
        if (WaitForSingleObject(process.get(), 0) == WAIT_OBJECT_0)
          continue;
        throw;
      }
      running = true;
      if (discover && session.empty()) {
        session = identify(process.get());
        extra.push_back(std::move(process));
      }
    }
  } while (Process32NextW(snapshot.get(), &entry));
  check(GetLastError() == ERROR_NO_MORE_FILES, "进程枚举中断");
  return running;
}
static INT_PTR CALLBACK waiting(HWND window, UINT msg, WPARAM w, LPARAM l) {
  if (auto result = ui::theme(window, msg, w, l))
    return result;
  if (msg == WM_INITDIALOG) {
    SetWindowLongPtrW(window, DWLP_USER, l);
    SetDlgItemTextW(window, 124, pending.c_str());
    SetTimer(window, 1, 1000, nullptr);
    if (automatic)
      ShowWindow(window, SW_SHOWMINNOACTIVE);
    return TRUE;
  }
  if (msg == WM_TIMER) {
    auto paths = reinterpret_cast<const std::vector<string> *>(
        GetWindowLongPtrW(window, DWLP_USER));
    try {
      if (!busy(*paths))
        EndDialog(window, IDOK);
    } catch (...) {
      EndDialog(window, IDABORT);
    }
    return TRUE;
  }
  if (msg == WM_COMMAND && LOWORD(w) == IDCANCEL) {
    EndDialog(window, IDCANCEL);
    return TRUE;
  }
  return FALSE;
}
bool idle(const std::vector<string> &wait) {
  if (!busy(wait))
    return true;
  // Release the ZIP read locks while the user is playing.
  packages.clear();
  if (activeProgress)
    activeProgress->close();
  auto choice = DialogBoxParamW(nullptr, MAKEINTRESOURCEW(110), nullptr,
                                waiting, reinterpret_cast<LPARAM>(&wait));
  check(choice == IDOK || choice == IDCANCEL, "无法确认进程退出");
  cancelled = choice == IDCANCEL;
  return !cancelled;
}
static void args() {
  int count = 0;
  auto argv = CommandLineToArgvW(GetCommandLineW(), &count);
  std::unique_ptr<void, decltype(&LocalFree)> guard(argv, LocalFree);
  check(argv && count, "参数错误");
  bool game = false;
  for (int i = 1; i < count; i++) {
    std::wstring option = argv[i];
    if (option == L"--auto" && !automatic) {
      automatic = true;
      continue;
    }
    bool isGame = option == L"--game-pid";
    check(((isGame && !game) || option == L"--wait-pid") && ++i < count,
          "参数错误");
    game |= isGame;
    std::wstring value = argv[i];
    check(value.find_first_not_of(L"0123456789") == std::wstring::npos,
          "PID 无效");
    auto pid = std::stoul(value);
    check(pid && pid != GetCurrentProcessId(), "PID 无效");
    Handle h(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE,
                         pid),
             CloseHandle);
    if (!h && GetLastError() == ERROR_INVALID_PARAMETER)
      continue;
    check(bool(h), "无法访问指定进程");
    if (isGame) {
      check(fs::equivalent(image(h.get()), root / "left4dead2.exe"),
            "游戏 PID 路径不符");
      session = identify(h.get());
    }
    extra.push_back(std::move(h));
  }
  check(count == 1 || automatic, "需要 --auto");
}
static bool disabled(const Json &prefs, const string &key) {
  return prefs.contains(key) && prefs.at(key).value("disabled", false);
}
static Projects scan(Json &prefs, Projects *previous = nullptr) {
  Projects projects;
  auto dir = home / "config";
  if (previous) {
    for (auto &old : *previous) {
      Project p;
      p.key = old.key;
      p.file = old.file;
      p.configText = old.configText;
      if (old.config)
        p.config = std::make_unique<Config>(*old.config);
      else {
        p.error = p.scanFailed = true;
        p.label = old.label;
      }
      projects.push_back(std::move(p));
    }
  } else if (fs::exists(dir))
    for (auto &entry : fs::directory_iterator(dir)) {
      if (!entry.is_regular_file() ||
          fold(entry.path().extension().u8string()) != ".json")
        continue;
      Project p;
      p.file = entry.path();
      p.key = fold(p.file.stem().u8string());
      p.label.clear();
      try {
        p.configText = load(p.file);
        p.config = std::make_unique<Config>(parse(p.configText));

      } catch (const std::exception &e) {
        p.error = true;
        p.label = e.what();
        p.scanFailed = true;
      }
      projects.push_back(std::move(p));
    }
  std::sort(projects.begin(), projects.end(),
            [](auto &a, auto &b) { return a.key < b.key; });
  for (auto &a : projects)
    for (auto &b : projects)
      if (&a != &b && a.config && b.config && !disabled(prefs, a.key) &&
          !disabled(prefs, b.key) &&
          overlap(a.config->files, b.config->files)) {
        a.error = a.conflict = true;
        a.label += "  目标冲突 " + b.key;
        a.scanFailed = true;
      }
  std::map<string, std::unique_ptr<Archive>> archives;
  std::map<string, string> hashes;
  std::map<std::pair<string, string>, string> versions;
  for (size_t i = 0; i < projects.size(); ++i) {
    auto &p = projects[i];
    if (previous) {
      auto &old = previous->at(i);
      if (old.conflict == p.conflict && !p.conflict &&
          old.disabled == disabled(prefs, p.key)) {
        p = std::move(old);
        continue;
      }
    }
    if (!p.config || p.conflict)
      continue;
    if (disabled(prefs, p.key)) {
      p.disabled = true;
      p.label = "已禁用";
      p.package = root / "left4dead2/addons/workshop" / (p.config->id + ".vpk");
      continue;
    }
    try {
      auto &c = *p.config;
      auto main = local(c.main);
      if (!fs::exists(main)) {
        p.label = "未安装";
        p.error = true;
        if (!automatic && confirm(c.name + " 未找到 " + c.main +
                                  "\n是否关闭该项目的更新检查？")) {
          prefs[p.key]["disabled"] = p.disabled = true;
          p.error = false;
          p.label = "已禁用";
        }
        continue;
      }
      p.installed = installedVersion(main, c.text);

      p.package = local("left4dead2/addons/workshop/" + c.id + ".vpk");
      if (!fs::exists(p.package)) {
        p.missingPackage = true;
        p.label = "缺少工坊包";
        p.error = true;
        continue;
      }
      auto &archive = archives[c.id];
      if (!archive)
        archive = std::make_unique<Archive>(p.package);
      auto &cached = versions[{
          c.id, c.addon ? "addon" : (c.text ? "text:" : "pe:") + c.source}];
      if (cached.empty())
        cached = remote(*archive, c);
      p.candidate = cached;
      if (!newer(p.candidate, p.installed)) {
        p.label = "无更新";
        continue;
      }

      if (!hashes.count(c.id))
        hashes[c.id] = digest(p.package);
      p.hash = hashes.at(c.id);
      if (prefs.contains(p.key) &&
          prefs.at(p.key).value("ignoredVersion", "") == p.candidate) {
        p.ignored = true;
        p.label = "已忽略";
        continue;
      }
      p.available = p.selected = true;
    } catch (const std::exception &e) {
      p.error = true;
      p.label = e.what();
      p.scanFailed = true;
    }
  }
  status = std::any_of(projects.begin(), projects.end(),
                       [](const Project &p) { return p.scanFailed; })
               ? 3
               : 0;
  return projects;
}
static int batch(Projects &projects) {
  std::vector<Project *> todo;
  for (auto &p : projects)
    if (p.selected && p.available)
      todo.push_back(&p);
  const size_t total = todo.size();
  size_t succeeded = 0;
  while (!todo.empty()) {
    std::vector<string> skipped;
    std::vector<Project *> deferred;
    ui::Progress progress;
    progress.total = todo.size();
    std::vector<Project *> failed;
    string errors;
    int code = 0;
    for (auto p : todo) {
      if (cancelled || code == 5 ||
          (code && !failed.empty() && failed.back()->config->stop)) {
        if (!cancelled && code != 5)
          deferred.push_back(p);
        skipped.push_back(p->name());
        continue;
      }
      ++progress.current;
      pending = wide(p->name() + "   " + p->installed + " → " + p->candidate);
      progress.name = pending;
      activeProgress = &progress;
      stage(L"正在校验更新");
      try {
        check(load(p->file) == p->configText &&
                  installedVersion(local(p->config->main), p->config->text) ==
                      p->installed,
              "配置或本地版本已变化，请重新检查");
        auto verify = [p]() -> Archive & {
          auto &archive = packages[p->config->id];
          if (!archive) {
            auto opened = std::make_unique<Archive>(p->package);
            check(digest(p->package) == p->hash, "工坊包已变化，请重新检查");
            archive = std::move(opened);
          }
          return *archive;
        };
        stage(L"正在准备文件");
        auto result =
            install(*p->config, verify, p->candidate, p->file, p->configText);
        if (cancelled)
          skipped.push_back(p->name());
        else if (result == 0)
          ++succeeded;
        else
          throw std::runtime_error("安装未完成");
      } catch (const std::exception &e) {
        failed.push_back(p);
        int failure = fs::exists(home / "transactions" / "active") ? 5
                      : dynamic_cast<const RolledBack *>(&e)       ? 4
                                                                   : 3;
        code = std::max(code, failure);
        errors += p->name() + "    " + e.what() + "\r\n";
      }
    }
    activeProgress = nullptr;
    packages.clear();
    progress.close();
    if (!code && skipped.empty())
      return 0;
    string summary = "共 " + std::to_string(total) + " 项，成功 " +
                     std::to_string(succeeded) + " 项，失败 " +
                     std::to_string(failed.size()) + " 项，跳过 " +
                     std::to_string(skipped.size()) + " 项。\r\n\r\n" + errors;
    for (auto &name : skipped)
      summary += "已跳过    " + name + "\r\n";
    if (code == 5)
      summary += "\r\n请重新打开更新器，优先恢复未完成的安装。";
    bool retry = code && code != 5 && !cancelled;
    if (!ui::Notice{
            L"更新结果", wide(summary),
            retry ? (deferred.empty() ? L"重试失败项目" : L"重试并继续安装")
                  : L""}
             .show() ||
        !retry)
      return code;
    failed.insert(failed.end(), deferred.begin(), deferred.end());
    todo = std::move(failed);
  }
  return 0;
}
static int run() {
  auto file = home / "preferences.json";
  Json data = Json::object();
  if (fs::exists(file)) {
    auto raw = load(file);
    try {
      data = parse(raw);
      check(data.is_object(), "偏好格式错误");
      (void)data.value("session", "");
      (void)data.value("partialSession", "");
      auto entries = data.value("projects", Json::object());
      check(entries.is_object(), "项目偏好格式错误");
      for (const auto &entry : entries) {
        (void)entry.value("disabled", false);
        (void)entry.value("ignoredVersion", "");
      }
      auto shown = data.value("shown", Json::object());
      check(shown.is_object(), "提示记录格式错误");
      for (const auto &item : shown)
        check(item.is_string(), "提示记录格式错误");
    } catch (const std::exception &) {
      if (automatic)
        return 3;
      if (!confirm("偏好文件损坏。是否备份原文件并重建？此前禁用或忽略的项目将"
                   "恢复检查。"))
        return 3;
      auto backup = file;
      backup += L".bak";
      for (unsigned n = 1; fs::exists(backup); ++n) {
        backup = file;
        backup += L".bak." + std::to_wstring(n);
      }
      fs::copy_file(file, backup);
      data = Json::object();
      save(file, data.dump());
    }
  }
  auto saved = data;
  Json prefs = data.value("projects", Json::object());
  check(prefs.is_object(), "项目偏好损坏");
  if (automatic && !session.empty() && data.value("session", "") == session)
    return 0;
  auto persist = [&] {
    if (!prefs.empty())
      data["projects"] = prefs;
    if (data != saved) {
      save(file, data.dump(2));
      saved = data;
    }
  };
  auto projects = scan(prefs);
  bool partial = false;
  Json shown = Json::object();
  if (automatic && !session.empty()) {
    shown = data.value("partialSession", "") == session
                ? data.value("shown", Json::object())
                : Json::object();
    for (auto &p : projects) {
      partial |= p.missingPackage || p.scanFailed;
      if (!p.available)
        continue;
      if (shown.value(p.key, "") == p.candidate)
        p.available = p.selected = false;
      else
        shown[p.key] = p.candidate;
    }
  }
  int action = IDCANCEL;
  Dashboard view{projects, prefs, automatic, [&](bool toggle) {
                   std::map<string, string> postponed;
                   for (auto &p : projects)
                     if (p.available && !p.selected)
                       postponed[p.key] = p.candidate;
                   persist();
                   projects = scan(prefs, toggle ? &projects : nullptr);
                   for (auto &p : projects)
                     if (p.available && postponed[p.key] == p.candidate)
                       p.selected = false;
                 }};
  if (!automatic || std::any_of(projects.begin(), projects.end(),
                                [](auto &p) { return p.available; })) {
    auto hwnd = CreateDialogParamW(nullptr, MAKEINTRESOURCEW(100), nullptr,
                                   dialog, reinterpret_cast<LPARAM>(&view));
    check(hwnd != nullptr, "界面初始化失败");
    if (!automatic && data.contains("window")) {
      auto &pos = data["window"];
      if (pos.is_array() && pos.size() == 4 &&
          std::all_of(pos.begin(), pos.end(),
                      [](const Json &v) { return v.is_number_integer(); })) {
        POINT point{pos[0].get<LONG>(), pos[1].get<LONG>()};
        MONITORINFO info{sizeof(info)};
        if (GetMonitorInfoW(MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST),
                            &info)) {
          auto area = info.rcWork;
          auto width =
              std::min(area.right - area.left,
                       std::max<LONG>(view.scale(464), pos[2].get<LONG>()));
          auto height =
              std::min((area.bottom - area.top) * 3 / 4,
                       std::max<LONG>(view.scale(340), pos[3].get<LONG>()));
          SetWindowPos(hwnd, nullptr,
                       std::clamp(point.x, area.left, area.right - width),
                       std::clamp(point.y, area.top, area.bottom - height),
                       width, height, SWP_NOZORDER | SWP_NOACTIVATE);
        }
      }
    }
    ShowWindow(hwnd, automatic ? SW_SHOWNOACTIVATE : SW_SHOW);
    if (automatic) {
      FLASHWINFO flash{sizeof(flash), hwnd, FLASHW_TRAY, 3, 0};
      FlashWindowEx(&flash);
    }
    MSG msg{};
    while (IsWindow(hwnd) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
      if (!IsDialogMessageW(hwnd, &msg)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
      }
    }
    action = view.result;
    auto r = view.remembered;
    if (r.right > r.left)
      data["window"] = {r.left, r.top, r.right - r.left, r.bottom - r.top};
  }
  persist();
  int result = action == IDOK ? batch(projects) : 0;
  status = std::max(status, result);
  if (automatic && !session.empty() && !result && !cancelled) {
    if (partial) {
      data["partialSession"] = session;
      data["shown"] = shown;
    } else {
      data.erase("partialSession");
      data.erase("shown");
      data["session"] = session;
    }
    persist();
  }
  return status;
}
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  int code = 2;
  try {
    wchar_t path[32768];
    auto len = GetModuleFileNameW(nullptr, path, 32768);
    check(len && len < 32768, "无法定位更新器");
    home = fs::canonical(path).parent_path();
    root = home.parent_path();
    check(fold(home.filename().u8string()) == "vpkupdater" &&
              fs::is_regular_file(local("left4dead2.exe")),
          "请安装至游戏根目录下的 VPKUpdater 文件夹");
    args();
    Handle directory(
        CreateFileW(root.c_str(), 0,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS,
                    nullptr),
        CloseHandle);
    BY_HANDLE_FILE_INFORMATION identity{};
    check(GetFileInformationByHandle(directory.get(), &identity),
          "无法识别游戏目录");
    auto key = std::to_wstring(identity.dwVolumeSerialNumber) + L"-" +
               std::to_wstring(identity.nFileIndexHigh) + L"-" +
               std::to_wstring(identity.nFileIndexLow);
    Handle mutex(
        CreateMutexW(nullptr, TRUE, (L"Global\\L4D2VPKUpdater-" + key).c_str()),
        CloseHandle);
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS)
      return 1;
    check(bool(mutex), "无法创建互斥锁");
    code = 5;
    for (auto dir : {home / "config", home / "transactions",
                     home / "transactions" / "active"})
      if (fs::exists(dir))
        check(!(GetFileAttributesW(dir.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT),
              "拒绝链接目录");
    if (recover())
      return 5;
    code = 3;
    if (automatic && session.empty())
      busy({}, true);
    return run();
  } catch (const std::exception &e) {
    report(e.what());
    return code;
  }
}
