#pragma once
#include <dwmapi.h>
#include <string>
#include <windows.h>
#include <commctrl.h>

namespace ui {

inline bool dark;
inline COLORREF ink, muted, accent, mint, white, border;
inline HBRUSH background;
inline void palette(HWND window) {
  DWORD light = 1, size = sizeof light;
  RegGetValueW(
      HKEY_CURRENT_USER,
      LR"(Software\Microsoft\Windows\CurrentVersion\Themes\Personalize)",
      L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
  dark = !light;
  BOOL enabled = dark;
  DwmSetWindowAttribute(window, 20, &enabled, sizeof enabled);
  ink = dark ? RGB(239, 244, 254) : RGB(24, 34, 53);
  muted = dark ? RGB(177, 190, 212) : RGB(83, 99, 125);
  accent = dark ? RGB(139, 183, 255) : RGB(33, 88, 201);
  white = dark ? RGB(26, 30, 39) : RGB(249, 250, 253);
  mint = dark ? RGB(36, 53, 81) : RGB(232, 240, 255);
  border = dark ? RGB(62, 72, 91) : RGB(211, 220, 235);

  if (background)
    DeleteObject(background);
  background = CreateSolidBrush(white);
}
inline void box(HDC dc, RECT r, COLORREF fill, COLORREF outline, int radius) {
  auto pen = CreatePen(PS_SOLID, 1, outline);
  auto brush = CreateSolidBrush(fill);
  auto oldPen = SelectObject(dc, pen);
  auto oldBrush = SelectObject(dc, brush);
  RoundRect(dc, r.left, r.top, r.right, r.bottom, radius, radius);
  SelectObject(dc, oldBrush);
  SelectObject(dc, oldPen);
  DeleteObject(brush);
  DeleteObject(pen);
}

inline HFONT font(HWND window, int percent) {
  LOGFONTW spec{};
  GetObjectW(reinterpret_cast<HFONT>(SendMessageW(window, WM_GETFONT, 0, 0)),
             sizeof spec, &spec);
  spec.lfWeight = FW_SEMIBOLD;
  spec.lfHeight = MulDiv(spec.lfHeight, percent, 100);
  return CreateFontIndirectW(&spec);
}

inline void text(HDC dc, RECT area, const std::wstring &value, COLORREF color,
                 UINT align = DT_LEFT) {
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, color);
  DrawTextW(dc, value.c_str(), -1, &area,
            DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX | align);
}

inline int pixels(HWND hwnd, int value) {
  return MulDiv(value, GetDpiForWindow(hwnd), 96);
}

// Paint the margin in the dialog, keeping native edit selection and caret
// handling.
inline void editFrame(HWND window, HWND edit, HDC dc) {
  RECT r{};
  GetWindowRect(edit, &r);
  MapWindowPoints(nullptr, window, reinterpret_cast<POINT *>(&r), 2);
  if (GetDlgCtrlID(edit) == 140)
    r.right += pixels(window, 18);
  else {
    int u = pixels(window, 1);
    int x = r.left - pixels(window, 14), y = (r.top + r.bottom) / 2,
        d = pixels(window, 5);
    auto icon = CreatePen(PS_SOLID, u, muted);
    auto oldIcon = SelectObject(dc, icon);
    auto oldBrush = SelectObject(dc, background);
    Ellipse(dc, x - d, y - d, x + d, y + d);
    MoveToEx(dc, x + d - 1, y + d - 1, nullptr);
    LineTo(dc, x + d * 2, y + d * 2);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldIcon);
    DeleteObject(icon);
    r.left -= pixels(window, 16);
    r.right += pixels(window, 24);
  }
  InflateRect(&r, pixels(window, 9), pixels(window, 5));
  auto pen = CreatePen(PS_SOLID, 1, GetFocus() == edit ? accent : border);
  auto old = SelectObject(dc, pen);
  auto brush = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
  int curve = pixels(window, 12);
  RoundRect(dc, r.left, r.top, r.right, r.bottom, curve, curve);
  SelectObject(dc, brush);
  SelectObject(dc, old);
  DeleteObject(pen);
}

struct Menu {
  HMENU handle = CreatePopupMenu();
  Menu() {
    MENUINFO info{sizeof(info)};
    info.fMask = MIM_BACKGROUND;
    info.hbrBack = background;
    SetMenuInfo(handle, &info);
  }
  Menu(const Menu &) = delete;
  ~Menu() { DestroyMenu(handle); }
  void add(int id, const wchar_t *label, bool checked = false) {
    AppendMenuW(handle, MF_OWNERDRAW | (checked ? MF_CHECKED : 0), id, label);
  }
  int show(HWND owner, POINT at) {
    return TrackPopupMenu(handle, TPM_RETURNCMD | TPM_RIGHTALIGN, at.x, at.y, 0,
                          owner, nullptr);
  }
};

inline void drawOption(HWND window, const DRAWITEMSTRUCT &item) {
  auto r = item.rcItem;
  auto dc = item.hDC;
  FillRect(dc, &r, background);
  if (item.itemState & ODS_SELECTED) {
    InflateRect(&r, -pixels(window, 3), -pixels(window, 2));
    box(dc, r, mint, mint, pixels(window, 10));
  }
  int pad = pixels(window, 12);
  r.left = item.rcItem.left + pad;
  r.right = item.rcItem.right - pad;
  auto old = SelectObject(
      dc, reinterpret_cast<HFONT>(SendMessageW(window, WM_GETFONT, 0, 0)));
  if (item.itemState & ODS_CHECKED)
    text(dc, r, L"●", accent, DT_RIGHT);
  r.right -= pad;
  text(dc, r, reinterpret_cast<const wchar_t *>(item.itemData), ink);
  SelectObject(dc, old);
}

inline LRESULT CALLBACK hover(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR,
                              DWORD_PTR) {
  if (msg == WM_MOUSEMOVE && !GetPropW(hwnd, L"Hover")) {
    TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
    TrackMouseEvent(&track);
    SetPropW(hwnd, L"Hover", reinterpret_cast<HANDLE>(1));
    InvalidateRect(hwnd, nullptr, FALSE);
  }
  if (msg == WM_MOUSELEAVE) {
    RemovePropW(hwnd, L"Hover");
    InvalidateRect(hwnd, nullptr, FALSE);
  }
  return DefSubclassProc(hwnd, msg, w, l);
}
inline void button(const DRAWITEMSTRUCT &item) {
  auto dc = item.hDC;
  auto r = item.rcItem;
  bool primary = item.CtlID == IDOK || item.CtlID == IDYES;
  bool hot = GetPropW(item.hwndItem, L"Hover") &&
             !IsIconic(GetParent(item.hwndItem)) &&
             !(item.itemState & ODS_DISABLED);
  bool off = item.itemState & ODS_DISABLED;
  bool pressed = item.itemState & ODS_SELECTED;
  FillRect(dc, &r, background);
  int unit = pixels(item.hwndItem, 12);
  bool focus =
      (item.itemState & ODS_FOCUS) && !(item.itemState & ODS_NOFOCUSRECT);
  auto fill = off       ? border
              : primary ? (pressed ? RGB(45, 106, 208) : accent)
              : pressed ? mint
                        : white;
  if (hot && !pressed)
    fill = primary ? (dark ? RGB(166, 200, 255) : RGB(41, 107, 223)) : mint;
  if (pressed && !primary)
    fill = border;
  if (item.CtlID != 134 || hot || pressed || focus)
    box(dc, r, fill, focus || hot ? accent : primary ? fill : border, unit);
  wchar_t label[128]{};
  GetWindowTextW(item.hwndItem, label, 128);
  if (item.CtlID == 131) {
    int x = r.right - pixels(item.hwndItem, 17), y = (r.top + r.bottom) / 2;
    int half = pixels(item.hwndItem, 4);
    auto pen = CreatePen(PS_SOLID, pixels(item.hwndItem, 2), muted);
    auto old = SelectObject(dc, pen);
    MoveToEx(dc, x - half, y - half / 2, nullptr);
    LineTo(dc, x, y + half / 2);
    LineTo(dc, x + half, y - half / 2);
    SelectObject(dc, old);
    DeleteObject(pen);
    r.left += unit;
    r.right = x - unit;
    text(dc, r, label, ink);
  } else
    text(dc, r, label, off ? muted : primary ? white : ink, DT_CENTER);
  if (primary && focus) {
    InflateRect(&r, -3, -3);
    DrawFocusRect(dc, &r);
  }
}

inline INT_PTR theme(HWND window, UINT msg, WPARAM w, LPARAM l) {
  if (msg == WM_PAINT) {
    auto edit = GetDlgItem(window, 130);
    if (!edit)
      edit = GetDlgItem(window, 140);
    if (edit && IsWindowVisible(edit)) {
      PAINTSTRUCT ps{};
      auto dc = BeginPaint(window, &ps);
      editFrame(window, edit, dc);
      EndPaint(window, &ps);
      return TRUE;
    }
  }
  if (msg == WM_COMMAND && (LOWORD(w) == 130 || LOWORD(w) == 140) &&
      (HIWORD(w) == EN_SETFOCUS || HIWORD(w) == EN_KILLFOCUS))
    InvalidateRect(window, nullptr, FALSE);
  if (msg == WM_MEASUREITEM) {
    auto &item = *reinterpret_cast<MEASUREITEMSTRUCT *>(l);
    if (item.CtlType == ODT_MENU) {
      item.itemWidth = pixels(window, 176);
      item.itemHeight = pixels(window, 34);
      return TRUE;
    }
  }
  if (msg == WM_INITDIALOG) {
    for (auto child = GetWindow(window, GW_CHILD); child;
         child = GetWindow(child, GW_HWNDNEXT)) {
      wchar_t cls[32]{};
      GetClassNameW(child, cls, 32);
      if (!_wcsicmp(cls, L"Button"))
        SetWindowSubclass(child, hover, 1, 0);
    }
    SetDlgItemTextW(window, IDCANCEL, L"关闭");
    if (GetDlgItem(window, 104))
      SetDlgItemTextW(window, 104, L"检查更新");
    if (GetDlgItem(window, 124)) {
      SetDlgItemTextW(window, 120, L"等待游戏退出");
      SetDlgItemTextW(window, 121, L"游戏和关联程序关闭后，将自动安装更新。");
      SetDlgItemTextW(window, IDCANCEL, L"取消等待");
    }
    if (GetDlgItem(window, 140))
      SetWindowTextW(window, L"项目详情");
    palette(window);
    SendMessageW(window, WM_SETICON, ICON_BIG,
                 reinterpret_cast<LPARAM>(LoadIconW(GetModuleHandleW(nullptr),
                                                    MAKEINTRESOURCEW(10))));
    auto title = font(window, 148);
    SendDlgItemMessageW(window, 120, WM_SETFONT,
                        reinterpret_cast<WPARAM>(title), TRUE);
  }
  if (msg == WM_SETTINGCHANGE) {
    palette(window);
    RedrawWindow(window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
  }
  if (msg == WM_DESTROY) {
    auto title = SendDlgItemMessageW(window, 120, WM_GETFONT, 0, 0);
    if (title != SendMessageW(window, WM_GETFONT, 0, 0))
      DeleteObject(reinterpret_cast<HFONT>(title));
  }
  if (msg == WM_CTLCOLORBTN || msg == WM_CTLCOLOREDIT ||
      msg == WM_CTLCOLORDLG || msg == WM_CTLCOLORSTATIC ||
      msg == WM_CTLCOLORLISTBOX) {
    auto dc = reinterpret_cast<HDC>(w);
    SetBkColor(dc, white);
    SetTextColor(dc, msg == WM_CTLCOLORSTATIC &&
                             GetDlgCtrlID(reinterpret_cast<HWND>(l)) == 120
                         ? ink
                         : muted);
    return reinterpret_cast<INT_PTR>(background);
  }
  if (msg == WM_DRAWITEM) {
    auto &item = *reinterpret_cast<DRAWITEMSTRUCT *>(l);
    if (item.CtlType == ODT_MENU) {
      drawOption(window, item);
      return TRUE;
    }
    if (item.CtlType == ODT_BUTTON) {
      button(item);
      return TRUE;
    }
  }
  return FALSE;
}
} // namespace ui
