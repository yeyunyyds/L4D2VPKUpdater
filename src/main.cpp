#include "platform.hpp"
#include "theme.hpp"
#include <algorithm>
#include <memory>
#include <shellapi.h>
#include <tlhelp32.h>
using Handle = std::unique_ptr<void, decltype(&CloseHandle)>;
static std::vector<Handle> extra;
static bool automatic = false, cancelled = false;
static string session;
static int status = 0;
static void report(const string &message) {
  MessageBoxW(nullptr, wide(message).c_str(), L"VPK Updater", MB_ICONERROR);
}
bool confirm(const string &message) {
  return MessageBoxW(nullptr, wide(message).c_str(), L"VPK Updater",
                     MB_YESNO | MB_ICONQUESTION) == IDYES;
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
      if (!fs::equivalent(image(process.get()), local(path)))
        continue;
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
    SetTimer(window, 1, 1000, nullptr);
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
struct Project {
  string key, label, installed, candidate, hash, configText;
  fs::path file, package;
  std::unique_ptr<Config> config;
  bool error = false, selected = false, available = false, conflict = false;
};
using Projects = std::vector<Project>;
static void drawProject(const DRAWITEMSTRUCT &item, const Project &p) {
  auto dc = item.hDC;
  RECT r = item.rcItem;
  int u = (r.bottom - r.top) / 10;
  bool selected = item.itemState & ODS_SELECTED;
  FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
  InflateRect(&r, -1, -u / 2);
  ui::box(dc, r, selected ? ui::mint : ui::white,
          selected ? ui::accent : ui::border, 2 * u);
  int mid = (r.top + r.bottom) / 2;
  RECT tick{r.left + 2 * u, mid - 3 * u / 2, r.left + 5 * u, mid + 3 * u / 2};
  ui::box(dc, tick, selected ? ui::accent : ui::white,
          selected ? ui::accent : ui::muted, u);
  if (selected) {
    auto pen = CreatePen(PS_SOLID, std::max(1, u / 3), ui::white);
    auto old = SelectObject(dc, pen);
    MoveToEx(dc, tick.left + u / 2, mid, nullptr);
    LineTo(dc, tick.left + u, mid + u / 2);
    LineTo(dc, tick.right - u / 2, mid - u * 3 / 4);
    SelectObject(dc, old);
    DeleteObject(pen);
  }
  RECT name{r.left + 7 * u, r.top + u, r.right - 22 * u, mid};
  auto font = ui::font(GetParent(item.hwndItem), 110);
  auto previous = SelectObject(dc, font);
  ui::text(dc, name, wide(p.config ? p.config->name : p.key), ui::ink);
  SelectObject(dc, previous);
  DeleteObject(font);
  RECT state{name.right, name.top, r.right - 2 * u, mid};
  ui::text(dc, state,
           p.available ? L"可更新"
           : p.error   ? L"需要检查"
                       : wide(p.label),
           p.available ? ui::accent
           : p.error   ? RGB(170, 71, 29)
                       : ui::muted,
           DT_RIGHT);
  RECT details{name.left, mid, state.right, r.bottom - u};
  string detail = p.key;
  if (p.error)
    detail = p.label;
  else if (!p.installed.empty()) {
    detail += "     " + p.installed;
    if (!p.candidate.empty() && p.candidate != p.installed)
      detail += "  →  " + p.candidate;
  }
  ui::text(dc, details, wide(detail), ui::muted);
  if (item.itemState & ODS_FOCUS) {
    InflateRect(&r, -3, -3);
    DrawFocusRect(dc, &r);
  }
}

static void refresh(HWND window, Projects &projects) {
  int count = 0;
  bool selected = false;
  for (size_t i = 0; i < projects.size(); ++i) {
    auto &p = projects[i];
    p.selected = SendDlgItemMessageW(window, 101, LB_GETSEL, i, 0) > 0;
    selected |= p.selected;
    if (p.selected && p.available)
      ++count;
  }
  for (int id : {102, 103})
    EnableWindow(GetDlgItem(window, id), selected);
  for (int id : {IDOK, 105})
    EnableWindow(GetDlgItem(window, id), count > 0);
  auto label = L"已选 " + std::to_wstring(count) + L" 项更新";
  SetDlgItemTextW(window, 123, label.c_str());
}

static INT_PTR CALLBACK dialog(HWND window, UINT msg, WPARAM w, LPARAM l) {
  if (auto result = ui::theme(window, msg, w, l))
    return result;
  if (msg == WM_MEASUREITEM) {
    reinterpret_cast<MEASUREITEMSTRUCT *>(l)->itemHeight = 60;
    return TRUE;
  }
  if (msg == WM_INITDIALOG) {
    SetWindowLongPtrW(window, DWLP_USER, l);
    auto &projects = *reinterpret_cast<Projects *>(l);
    RECT area{};
    GetClientRect(GetDlgItem(window, 101), &area);
    SendDlgItemMessageW(window, 101, LB_SETITEMHEIGHT, 0, area.bottom / 3);
    int updates = 0;
    for (auto &p : projects) {
      auto description =
          wide(p.key + " " + p.installed + " " + p.candidate + " " + p.label);
      auto index =
          SendDlgItemMessageW(window, 101, LB_ADDSTRING, 0,
                              reinterpret_cast<LPARAM>(description.c_str()));
      if (p.available) {
        ++updates;
        SendDlgItemMessageW(window, 101, LB_SETSEL, TRUE, index);
      }
    }
    auto title = updates ? L"发现 " + std::to_wstring(updates) + L" 项更新"
                         : std::wstring(L"项目管理");
    SetDlgItemTextW(window, 120, title.c_str());
    SetDlgItemTextW(window, 121,
                    updates ? L"点选项目后，退出游戏即可安装。"
                            : L"点选项目可管理更新偏好。");
    if (projects.empty()) {
      ShowWindow(GetDlgItem(window, 101), SW_HIDE);
      SetDlgItemTextW(
          window, 122,
          L"尚未添加项目\r\n请将项目 JSON 放入 VPKUpdater\\config 文件夹");
      SetDlgItemTextW(window, 121, L"添加配置后，点击「重新检查」。");
    } else
      ShowWindow(GetDlgItem(window, 122), SW_HIDE);
    if (automatic)
      for (int id : {102, 103, 104})
        ShowWindow(GetDlgItem(window, id), SW_HIDE);
    if (!updates)
      SetDlgItemTextW(window, IDCANCEL, L"关闭");
    refresh(window, projects);
    return TRUE;
  }
  auto projects =
      reinterpret_cast<Projects *>(GetWindowLongPtrW(window, DWLP_USER));
  if (!projects)
    return FALSE;
  if (msg == WM_DRAWITEM && w == 101) {
    auto &item = *reinterpret_cast<DRAWITEMSTRUCT *>(l);
    if (item.itemID < projects->size())
      drawProject(item, projects->at(item.itemID));
    return TRUE;
  }
  if (msg == WM_COMMAND) {
    int action = LOWORD(w);
    if (action == 101) {
      if (HIWORD(w) == LBN_SELCHANGE)
        refresh(window, *projects);
      return TRUE;
    }
    if (action != IDCANCEL && !IsWindowEnabled(GetDlgItem(window, action)))
      return TRUE;
    refresh(window, *projects);
    EndDialog(window, action);
    return TRUE;
  }
  return FALSE;
}
static bool disabled(const Json &prefs, const string &key) {
  return prefs.contains(key) && prefs.at(key).value("disabled", false);
}
static Projects scan(Json &prefs) {
  Projects projects;
  auto dir = home / "config";
  if (fs::exists(dir))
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
        status = 3;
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
        status = 3;
      }
  std::map<string, std::unique_ptr<Archive>> archives;
  std::map<string, string> hashes;
  for (auto &p : projects) {
    if (!p.config || p.conflict)
      continue;
    if (disabled(prefs, p.key)) {
      p.label = "已禁用";
      continue;
    }
    try {
      auto &c = *p.config;
      auto main = local(c.main);
      if (!fs::exists(main)) {
        p.label = "未安装";
        if (confirm(c.name + " 未找到 " + c.main +
                    "\n是否关闭该项目的更新检查？"))
          prefs[p.key]["disabled"] = true;
        continue;
      }
      p.installed = installedVersion(main, c.text);

      p.package = local("left4dead2/addons/workshop/" + c.id + ".vpk");
      if (!fs::exists(p.package)) {
        p.label = "缺少工坊包";
        continue;
      }
      auto &archive = archives[c.id];
      if (!archive)
        archive = std::make_unique<Archive>(p.package);
      p.candidate = remote(*archive, c);
      if (!newer(p.candidate, p.installed)) {
        p.label = "无更新";
        continue;
      }

      if (prefs.contains(p.key) &&
          prefs.at(p.key).value("ignoredVersion", "") == p.candidate) {
        p.label = "已忽略";
        continue;
      }
      if (!hashes.count(c.id))
        hashes[c.id] = digest(p.package);
      p.hash = hashes.at(c.id);
      p.available = true;
    } catch (const std::exception &e) {
      p.error = true;
      p.label = e.what();
      status = 3;
    }
  }
  return projects;
}
static int run() {
  auto file = home / "preferences.json";
  auto data = fs::exists(file) ? parse(load(file)) : Json::object();
  auto saved = data;
  Json prefs = data.value("projects", Json::object());
  check(prefs.is_object(), "项目偏好损坏");
  if (automatic && !session.empty() && data.value("session", "") == session)
    return 0;
  for (;;) {
    auto projects = scan(prefs);
    int action = IDCANCEL;
    if (!automatic || status ||
        std::any_of(projects.begin(), projects.end(),
                    [](auto &p) { return p.available; })) {
      action =
          int(DialogBoxParamW(nullptr, MAKEINTRESOURCEW(100), nullptr, dialog,
                              reinterpret_cast<LPARAM>(&projects)));
      check(action != -1, "界面初始化失败");
    }
    for (auto &p : projects)
      if (p.selected) {
        if (action == 102)
          prefs[p.key]["disabled"] = !disabled(prefs, p.key);
        if (action == 103 && prefs.contains(p.key))
          prefs[p.key].erase("ignoredVersion");
        if (action == 105 && p.available)
          prefs[p.key]["ignoredVersion"] = p.candidate;
      }
    if (!prefs.empty())
      data["projects"] = prefs;
    if (data != saved) {
      save(file, data.dump(2));
      saved = data;
    }
    if (action >= 102 && action <= 104)
      continue;
    if (action == IDOK)
      for (auto &p : projects)
        if (p.selected && p.available) {
          int result = 0;
          try {
            check(load(p.file) == p.configText && digest(p.package) == p.hash &&
                      installedVersion(local(p.config->main), p.config->text) == p.installed,
                  "配置、安装或包已变化，请重新检查");
            result = install(*p.config, p.package, p.hash, p.candidate, p.file,
                             p.configText);
          } catch (const std::exception &e) {
            report(p.key + "\n" + e.what());
            result = fs::exists(home / "transactions" / "active") ? 5 : 3;
          }
          status = std::max(status, result);
          if (cancelled || result == 5 || (result && p.config->stop))
            break;
        }
    if (automatic && !session.empty() && !status && !cancelled) {
      data["session"] = session;
      save(file, data.dump(2));
    }
    return status;
  }
}
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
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
