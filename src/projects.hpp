#pragma once
#include "feedback.hpp"
#include "scrollbar.hpp"
#include "theme.hpp"
#include <algorithm>
#include <commctrl.h>
#include <functional>
#include <shellapi.h>
#include <windowsx.h>

struct Project {
  string key, label, installed, candidate, hash, configText;
  fs::path file, package;
  std::unique_ptr<Config> config;
  bool error = false, selected = false, available = false, conflict = false;
  bool disabled = false, ignored = false, missingPackage = false,
       scanFailed = false;
  string name() const { return config ? config->name : key; }
};
using Projects = std::vector<Project>;
inline string compact(string value) {
  if (std::count(value.begin(), value.end(), '.') == 3 &&
      value.substr(value.size() - 2) == ".0")
    value.resize(value.size() - 2);
  return value;
}
struct DetailView {
  Project &project;
  ProjectScroll scroll;
};
inline INT_PTR CALLBACK details(HWND window, UINT msg, WPARAM w, LPARAM l) {
  if (auto result = ui::theme(window, msg, w, l))
    return result;
  if (msg == WM_INITDIALOG) {
    auto &view = *reinterpret_cast<DetailView *>(l);
    auto &p = view.project;
    auto &scroll = view.scroll;
    scroll.multiline = true;
    scroll.list = GetDlgItem(window, 140);
    scroll.bar = GetDlgItem(window, 141);
    SetWindowSubclass(scroll.bar, ProjectScroll::proc, 1,
                      reinterpret_cast<DWORD_PTR>(&scroll));
    SetWindowSubclass(scroll.list, ProjectScroll::editProc, 1,
                      reinterpret_cast<DWORD_PTR>(&scroll));
    SetDlgItemTextW(window, 120, wide(p.name()).c_str());
    string text = "配置   " + p.key + ".json\r\n";
    if (p.config) {
      auto &c = *p.config;
      text += "Workshop ID   " + c.id + "\r\n安装位置   " + c.main + "\r\n";
      if (!p.installed.empty())
        text += "本地版本   " + p.installed + "\r\n";
      if (!p.candidate.empty())
        text += "工坊版本   " + p.candidate + "\r\n";
    }
    text += "\r\n" + p.label;
    if (p.config && !p.config->changelog.empty()) {
      text += "\r\n更新日志\r\n";
      try {
        Archive package(p.package);
        auto notes = package.read(p.config->changelog, 1 << 20);
        check(notes.find('\0') == string::npos &&
                  MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                      notes.c_str(), -1, nullptr, 0) > 0,
              "非 UTF-8 文本");
        for (char c : notes) {
          if (c == '\n' && text.back() != '\r')
            text += '\r';
          text += c;
        }
      } catch (const std::exception &e) {
        text += "无法读取日志  " + string(e.what());
      }
    }
    SetDlgItemTextW(window, 140, wide(text).c_str());
    return TRUE;
  }
  if (msg == WM_COMMAND && LOWORD(w) == IDCANCEL) {
    EndDialog(window, 0);
    return TRUE;
  }
  return FALSE;
}

struct Dashboard {
  Projects &projects;
  Json &prefs;
  bool automatic;
  std::function<void(bool)> reload;
  ProjectScroll scroll;
  int result = IDCANCEL;
  RECT remembered{};
  HWND tip = nullptr;
  std::wstring hint;
  string animated;
  ULONGLONG started = 0;
  void finish(int action) {
    if (!automatic && !IsIconic(window))
      GetWindowRect(window, &remembered);
    result = action;
    DestroyWindow(window);
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
  }
  void tooltip(LPARAM point) {
    auto hit = SendMessageW(list, LB_ITEMFROMPOINT, 0, point);
    if (HIWORD(hit) || LOWORD(hit) >= rows.size())
      return;
    auto &p = projects[rows[LOWORD(hit)]];
    RECT area{};
    GetClientRect(list, &area);
    auto right = area.right - GET_X_LPARAM(point);
    auto value = wide(p.name() + "  ·  " + p.key + ".json");
    if (right <= scale(46))
      value = L"项目详情与更多操作";
    else if (!automatic && right <= scale(100) && p.config)
      value = p.disabled ? L"启用自动检查" : L"关闭自动检查";
    else if (GET_X_LPARAM(point) < scale(42) && p.available)
      value = L"勾选参与本次更新";
    else if (p.config)
      value += L"\r\n" + (root / fs::u8path(p.config->main)).wstring();
    if (hint == value)
      return;
    hint = value;
    TOOLINFOW tool{sizeof(tool)};
    tool.hwnd = window;
    tool.uFlags = TTF_IDISHWND;
    tool.uId = reinterpret_cast<UINT_PTR>(list);
    tool.lpszText = hint.data();
    SendMessageW(tip, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&tool));
  }
  static constexpr const wchar_t *filters[] = {
      L"全部项目", L"可更新", L"已忽略", L"已禁用", L"需要检查"};
  int filter = 0;
  void chooseFilter() {
    ui::Menu menu;
    for (int i = 0; i < int(std::size(filters)); ++i)
      menu.add(i + 1, filters[i], i == filter);
    RECT r{};
    GetWindowRect(GetDlgItem(window, 131), &r);
    int choice = menu.show(window, {r.right, r.bottom});
    if (choice > 0) {
      filter = choice - 1;
      SetDlgItemTextW(window, 131, filters[filter]);
      rebuild();
    }
  }
  void rescan(bool toggle) {
    int top = scroll.top();
    try {
      reload(toggle);
      rebuild();
      scroll.scroll(top);
    } catch (const std::exception &e) {
      ui::Notice{L"刷新失败", wide(e.what()), L""}.show(window);
    }
  }
  HWND window = nullptr, list = nullptr;
  std::vector<size_t> rows;
  int scale(int n) const { return MulDiv(n, GetDpiForWindow(window), 96); }
  int rowHeight() const { return scale(58); }
  void layout(bool initial) {
    int top = automatic ? 120 : 166;
    MONITORINFO info{sizeof(info)};
    GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &info);
    auto work = info.rcWork;
    if (initial) {
      RECT frame{}, client{};
      GetWindowRect(window, &frame);
      GetClientRect(window, &client);
      int count = automatic ? std::clamp(int(rows.size()), 1, 6) : 7;
      int height = scale(top + 72) + count * rowHeight() + frame.bottom -
                   frame.top - client.bottom;
      height = std::min(height, int(work.bottom - work.top) * 3 / 4);
      int width =
          std::min(scale(automatic ? 568 : 680), int(work.right - work.left));
      SetWindowPos(window, nullptr, (work.left + work.right - width) / 2,
                   (work.top + work.bottom - height) / 2, width, height,
                   SWP_NOZORDER | SWP_NOACTIVATE);
    }
    RECT area{};
    GetClientRect(window, &area);
    int width = area.right, height = area.bottom, pad = scale(22);
    auto place = [&](int id, int x, int y, int dx, int dy) {
      MoveWindow(GetDlgItem(window, id), x, y, dx, dy, TRUE);
    };
    place(120, pad, scale(15), width - scale(170), scale(32));
    place(121, pad, scale(49), width - 2 * pad, scale(23));
    if (!automatic) {
      place(104, width - pad - scale(108), scale(20), scale(108), scale(34));
      place(134, width - pad - scale(182), scale(83), scale(22), scale(22));
      place(130, pad + scale(25), scale(84), width - 2 * pad - scale(210),
            scale(20));
      place(131, width - pad - scale(140), scale(79), scale(140), scale(30));
    }
    place(132, pad, scale(top - 38), scale(104), scale(29));
    place(123, pad + scale(110), scale(top - 33), width - 2 * pad - scale(110),
          scale(24));
    int listHeight = std::max(scale(30), height - scale(top + 72));
    place(101, pad, scale(top), width - 2 * pad - scale(14), listHeight);
    place(133, width - pad - scale(13), scale(top), scale(13), listHeight);
    InvalidateRect(scroll.bar, nullptr, FALSE);
    SendMessageW(list, LB_SETITEMHEIGHT, 0, rowHeight());
    place(122, pad, scale(top) + std::max(0, (listHeight - scale(48)) / 2),
          width - 2 * pad, scale(48));
    place(IDOK, width - pad - scale(140), height - scale(55), scale(140),
          scale(36));
    place(IDCANCEL, width - pad - scale(250), height - scale(55), scale(100),
          scale(36));
    InvalidateRect(window, nullptr, TRUE);
  }
  void refresh() {
    int count = 0, available = 0;
    for (auto i : rows) {
      available += projects[i].available;
      count += projects[i].selected;
    }
    auto summary = L"已选 " + std::to_wstring(count) + L" / " +
                   std::to_wstring(available) + L" 项更新";
    SetDlgItemTextW(window, 123, summary.c_str());
    SetDlgItemTextW(window, 132,
                    count && count == available ? L"取消全选" : L"全选更新");
    EnableWindow(GetDlgItem(window, 132), available > 0);
    EnableWindow(GetDlgItem(window, IDOK), count > 0);
    SetDlgItemTextW(window, IDOK,
                    automatic                     ? L"确认更新"
                    : count && count == available ? L"更新全部"
                                                  : L"更新所选");
    InvalidateRect(list, nullptr, FALSE);
  }
  void rebuild() {
    wchar_t search[256]{};
    GetDlgItemTextW(window, 130, search, 256);

    auto query = fold(fs::path(search).u8string());
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    rows.clear();
    int updates = 0;
    for (size_t i = 0; i < projects.size(); i++) {
      auto &p = projects[i];
      updates += p.available;
      if (automatic && !p.available)
        continue;
      if ((filter == 1 && !p.available) || (filter == 2 && !p.ignored) ||
          (filter == 3 && !p.disabled) || (filter == 4 && !p.error))
        continue;
      if (!query.empty() &&
          fold(p.name() + " " + p.key + " " + (p.config ? p.config->id : ""))
                  .find(query) == string::npos)
        continue;
      auto label = wide(p.name() + " " + p.installed + " " + p.candidate + " " +
                        p.label);
      rows.push_back(i);
      SendMessageW(list, LB_ADDSTRING, 0,
                   reinterpret_cast<LPARAM>(label.c_str()));
      SendMessageW(list, LB_SETSEL, p.selected, rows.size() - 1);
    }
    SendMessageW(list, LB_SETTOPINDEX, 0, 0);
    auto title = automatic ? L"发现 " + std::to_wstring(updates) + L" 项更新"
                           : std::wstring(L"更新管理");
    auto subtitle =
        automatic
            ? std::wstring(L"游戏退出后自动安装，未勾选的项目下次再提醒。")
            : std::to_wstring(projects.size()) + L" 个项目    ·    " +
                  std::to_wstring(updates) + L" 项可更新";
    SetDlgItemTextW(window, 120, title.c_str());
    SetDlgItemTextW(window, 121, subtitle.c_str());
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(scroll.bar, nullptr, FALSE);
    ShowWindow(list, rows.empty() ? SW_HIDE : SW_SHOW);
    ShowWindow(GetDlgItem(window, 122), rows.empty() ? SW_SHOW : SW_HIDE);
    SetDlgItemTextW(
        window, 122,
        projects.empty()
            ? L"尚未添加项目\r\n请将 JSON 放入 VPKUpdater\\config 后重新检查。"
            : L"没有匹配的项目");
    refresh();
  }
  void select(bool value) {
    for (size_t i = 0; i < rows.size(); ++i) {
      auto &p = projects[rows[i]];
      p.selected = p.available && value;
      SendMessageW(list, LB_SETSEL, p.selected, i);
    }
    refresh();
  }
  void change() {
    for (size_t i = 0; i < rows.size(); ++i) {
      auto &p = projects[rows[i]];
      p.selected = p.available && SendMessageW(list, LB_GETSEL, i, 0) > 0;
      if (!p.available)
        SendMessageW(list, LB_SETSEL, FALSE, i);
    }
    refresh();
  }
  void draw(const DRAWITEMSTRUCT &item) {
    if (item.itemID >= rows.size())
      return;
    auto &p = projects[rows[item.itemID]];
    auto dc = item.hDC;
    RECT r = item.rcItem;
    FillRect(dc, &r, ui::background);
    auto y = (r.top + r.bottom) / 2;
    int u = scale(1);
    InflateRect(&r, -1, -scale(2));
    ui::box(dc, r, p.selected ? ui::mint : ui::white,
            p.selected ? ui::accent : ui::border, scale(12));
    if (p.available) {
      RECT tick{scale(14), y - scale(9), scale(32), y + scale(9)};
      ui::box(dc, tick, p.selected ? ui::accent : ui::white,
              p.selected ? ui::accent : ui::muted, scale(6));
      if (p.selected) {
        auto pen = CreatePen(PS_SOLID, scale(2), ui::white);
        auto old = SelectObject(dc, pen);
        MoveToEx(dc, scale(18), y, nullptr);
        LineTo(dc, scale(22), y + scale(4));
        LineTo(dc, scale(28), y - scale(4));
        SelectObject(dc, old);
        DeleteObject(pen);
      }
    }
    auto right = r.right - scale(automatic ? 48 : 108);
    RECT name{scale(44), r.top + scale(4), right - scale(96), y};
    auto bold = ui::font(window, 108);
    auto old = SelectObject(dc, bold);
    ui::text(dc, name, wide(p.name()), ui::ink);
    SelectObject(dc, old);
    DeleteObject(bold);
    RECT badge{name.right, name.top, right, y};
    ui::text(dc, badge,
             p.available ? L"可更新"
             : p.error   ? L"查看问题"
                         : wide(p.label),
             p.available ? ui::accent
             : p.error   ? (ui::dark ? RGB(255, 189, 129) : RGB(161, 66, 16))
                         : ui::muted,
             DT_RIGHT);
    string description = compact(p.installed);
    if (!p.candidate.empty() && newer(p.candidate, p.installed))
      description += "  →  " + compact(p.candidate);
    if (description.empty())
      description = p.key;
    if (p.error)
      description = p.label;
    ui::text(dc, {name.left, y, right, r.bottom - scale(3)}, wide(description),
             ui::muted);
    if (!automatic && p.config) {
      int x = r.right - scale(92);
      RECT track{x, y - scale(10), x + scale(38), y + scale(10)};
      auto fill = p.disabled ? ui::muted : ui::accent;
      ui::box(dc, track, fill, fill, scale(20));
      int offset = p.disabled ? 3 : 21;
      if (animated == p.key) {
        int remaining = 120 - int(GetTickCount64() - started);
        if (remaining > 0)
          offset += MulDiv(p.disabled ? 18 : -18, remaining, 120);
      }
      x += scale(offset);
      ui::box(dc, {x, y - scale(7), x + scale(14), y + scale(7)}, ui::white,
              ui::white, scale(14));
    }
    ui::text(dc, {r.right - scale(44), r.top, r.right, r.bottom}, L"•••",
             ui::muted, DT_CENTER);
    if (item.itemState & ODS_FOCUS) {
      InflateRect(&r, -3 * u, -3 * u);
      DrawFocusRect(dc, &r);
    }
  }
  void operate(int row, int action) {
    if (row < 0 || size_t(row) >= rows.size())
      return;
    auto &p = projects[rows[row]];
    if (action == 0) {
      RECT rect{};
      SendMessageW(list, LB_GETITEMRECT, row, reinterpret_cast<LPARAM>(&rect));
      POINT at{rect.right - scale(10), rect.bottom};
      ClientToScreen(list, &at);
      ui::Menu menu;
      menu.add(1, p.config && !p.config->changelog.empty() ? L"详情与更新日志"
                                                           : L"查看详情");
      if (p.config)
        menu.add(2, L"打开 Workshop 页面");
      if (p.available || p.ignored)
        menu.add(3, p.ignored ? L"恢复提醒" : L"此版本不再提醒");
      if (!automatic && p.config)
        menu.add(4, p.disabled ? L"启用自动检查" : L"禁用自动检查");
      action = menu.show(window, at);
    }
    if (action == 1) {
      DetailView detail{p, {}};
      DialogBoxParamW(nullptr, MAKEINTRESOURCEW(112), window, details,
                      reinterpret_cast<LPARAM>(&detail));
    }
    if (action == 2 && p.config) {
      auto url =
          wide("https://steamcommunity.com/sharedfiles/filedetails/?id=" +
               p.config->id);
      if (reinterpret_cast<INT_PTR>(ShellExecuteW(window, L"open", url.c_str(),
                                                  nullptr, nullptr,
                                                  SW_SHOWNORMAL)) <= 32)
        ui::Notice{L"无法打开工坊页面", url, L""}.show(window);
    }
    if (action == 3) {
      auto top = SendMessageW(list, LB_GETTOPINDEX, 0, 0);
      if (p.ignored)
        prefs[p.key].erase("ignoredVersion");
      else
        prefs[p.key]["ignoredVersion"] = p.candidate;
      p.available = p.ignored;
      p.ignored = !p.ignored;
      p.selected = p.available;
      p.label = p.ignored ? "已忽略" : "";
      rebuild();
      SendMessageW(list, LB_SETTOPINDEX, top, 0);
      if (automatic && rows.empty())
        finish(IDCANCEL);
    }
    if (action == 4 && p.config) {
      prefs[p.key]["disabled"] = !p.disabled;
      animated = p.key;
      rescan(true);
      started = GetTickCount64();
      SetTimer(window, 42, 16, nullptr);
    }
  }
};
inline LRESULT CALLBACK projectList(HWND list, UINT msg, WPARAM w, LPARAM l,
                                    UINT_PTR, DWORD_PTR data) {
  auto &view = *reinterpret_cast<Dashboard *>(data);
  if (msg == WM_MOUSEMOVE)
    view.tooltip(l);
  if (msg == WM_MOUSEWHEEL) {
    view.scroll.turn(w);
    return 0;
  }
  if (msg == WM_KEYDOWN || msg == LB_SETTOPINDEX || msg == WM_VSCROLL ||
      msg == WM_TIMER)
    InvalidateRect(view.scroll.bar, nullptr, FALSE);
  if (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN) {
    auto hit = SendMessageW(list, LB_ITEMFROMPOINT, 0, l);
    if (!HIWORD(hit) && LOWORD(hit) < view.rows.size()) {
      int row = LOWORD(hit);
      RECT area{};
      GetClientRect(list, &area);
      int offset = area.right - GET_X_LPARAM(l);
      if (msg == WM_RBUTTONDOWN || offset <= view.scale(46)) {
        view.operate(row, 0);
        return 0;
      }
      if (!view.automatic && offset <= view.scale(100)) {
        view.operate(row, 4);
        return 0;
      }
      if (!view.projects[view.rows[row]].available) {
        view.operate(row, 1);
        return 0;
      }
    }
  }
  if (msg == WM_KEYDOWN && (w == VK_APPS || w == VK_F10 || w == VK_RETURN)) {
    view.operate(int(SendMessageW(list, LB_GETCARETINDEX, 0, 0)), 0);
    return 0;
  }
  if (msg == WM_KEYDOWN && w == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) {
    view.select(true);
    return 0;
  }
  return DefSubclassProc(list, msg, w, l);
}
inline INT_PTR CALLBACK dialog(HWND window, UINT msg, WPARAM w, LPARAM l) {
  if (auto result = ui::theme(window, msg, w, l))
    return result;
  if (msg == WM_MEASUREITEM) {
    reinterpret_cast<MEASUREITEMSTRUCT *>(l)->itemHeight = 58;
    return TRUE;
  }
  auto view =
      reinterpret_cast<Dashboard *>(GetWindowLongPtrW(window, DWLP_USER));
  if (msg == WM_INITDIALOG) {
    view = reinterpret_cast<Dashboard *>(l);
    view->window = window;
    view->list = GetDlgItem(window, 101);
    view->tip =
        CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
                        WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT,
                        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, window,
                        nullptr, GetModuleHandleW(nullptr), nullptr);
    TOOLINFOW tool{sizeof(tool)};
    tool.hwnd = window;
    tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    tool.uId = reinterpret_cast<UINT_PTR>(view->list);
    tool.lpszText = const_cast<wchar_t *>(L"项目详情");
    SendMessageW(view->tip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
    SendMessageW(view->tip, TTM_SETMAXTIPWIDTH, 0, view->scale(480));
    SetDlgItemTextW(window, 134, L"×");
    ShowWindow(GetDlgItem(window, 134), SW_HIDE);
    view->scroll.list = view->list;
    view->scroll.bar = GetDlgItem(window, 133);
    SetWindowSubclass(view->scroll.bar, ProjectScroll::proc, 1,
                      reinterpret_cast<DWORD_PTR>(&view->scroll));
    SetWindowLongPtrW(window, DWLP_USER, l);
    SetWindowLongW(window, GWL_STYLE,
                   GetWindowLongW(window, GWL_STYLE) |
                       (view->automatic ? 0 : WS_THICKFRAME));
    SetWindowSubclass(view->list, projectList, 1,
                      reinterpret_cast<DWORD_PTR>(view));
    SetDlgItemTextW(window, 131, Dashboard::filters[0]);
    SendDlgItemMessageW(window, 130, EM_SETCUEBANNER, TRUE,
                        reinterpret_cast<LPARAM>(L"搜索项目或 Workshop ID"));
    if (view->automatic) {
      SetDlgItemTextW(window, IDCANCEL, L"下次再说");
      for (int id : {104, 130, 131})
        ShowWindow(GetDlgItem(window, id), SW_HIDE);
    }
    view->rebuild();
    view->layout(true);
    return !view->automatic;
  }
  if (!view)
    return FALSE;
  if (msg == WM_TIMER && w == 42) {
    if (GetTickCount64() - view->started >= 120) {
      KillTimer(window, 42);
      view->animated.clear();
    }
    InvalidateRect(view->list, nullptr, FALSE);
    return TRUE;
  }
  if (msg == WM_CLOSE) {
    view->finish(IDCANCEL);
    return TRUE;
  }
  if (msg == WM_GETMINMAXINFO) {
    auto info = reinterpret_cast<MINMAXINFO *>(l);
    info->ptMinTrackSize = {view->scale(464),
                            view->scale(view->automatic ? 220 : 340)};
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST),
                    &monitor);
    info->ptMaxTrackSize.y =
        (monitor.rcWork.bottom - monitor.rcWork.top) * 3 / 4;
    info->ptMinTrackSize.y =
        std::min(info->ptMaxTrackSize.y, info->ptMinTrackSize.y);
    return TRUE;
  }
  if (msg == WM_SIZE && w != SIZE_MINIMIZED) {
    view->layout(false);
    return TRUE;
  }
  if (msg == WM_DRAWITEM && w == 101) {
    view->draw(*reinterpret_cast<DRAWITEMSTRUCT *>(l));
    return TRUE;
  }
  if (msg == WM_COMMAND) {
    auto id = LOWORD(w);
    if (id == 101 && HIWORD(w) == LBN_SELCHANGE)
      view->change();
    if (id == 131 && HIWORD(w) == BN_CLICKED)
      view->chooseFilter();
    if (id == 134) {
      SetDlgItemTextW(window, 130, L"");
      SetFocus(GetDlgItem(window, 130));
    }
    if (id == 130 && HIWORD(w) == EN_CHANGE) {
      ShowWindow(GetDlgItem(window, 134),
                 GetWindowTextLengthW(GetDlgItem(window, 130)) ? SW_SHOWNA
                                                               : SW_HIDE);
      view->rebuild();
    }
    if (id == 132) {
      bool select =
          std::any_of(view->rows.begin(), view->rows.end(), [&](size_t i) {
            auto &p = view->projects[i];
            return p.available && !p.selected;
          });
      view->select(select);
    }
    if (id == IDOK) {
      if (!IsWindowEnabled(GetDlgItem(window, IDOK)))
        return TRUE;
      for (auto &p : view->projects)
        p.selected = false;
      view->change();
      view->finish(IDOK);
    }
    if (id == 104)
      view->rescan(false);
    if (id == IDCANCEL)
      view->finish(id);
    return TRUE;
  }
  return FALSE;
}
