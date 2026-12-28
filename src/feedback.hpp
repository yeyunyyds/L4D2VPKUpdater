#pragma once
#include "platform.hpp"
#include "scrollbar.hpp"

namespace ui {
struct Notice {
  std::wstring title, message, action;
  ProjectScroll scroll;
  static INT_PTR CALLBACK proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (auto r = theme(hwnd, msg, w, l))
      return r;
    if (msg == WM_INITDIALOG) {
      auto &n = *reinterpret_cast<Notice *>(l);
      SetWindowTextW(hwnd, L"VPK Updater");
      SetDlgItemTextW(hwnd, 120, n.title.c_str());
      n.scroll.multiline = true;
      n.scroll.list = GetDlgItem(hwnd, 140);
      n.scroll.bar = GetDlgItem(hwnd, 141);
      SetWindowSubclass(n.scroll.bar, ProjectScroll::proc, 1,
                        reinterpret_cast<DWORD_PTR>(&n.scroll));
      SetWindowSubclass(n.scroll.list, ProjectScroll::editProc, 1,
                        reinterpret_cast<DWORD_PTR>(&n.scroll));
      SetWindowTextW(n.scroll.list, n.message.c_str());
      if (n.action.empty())
        ShowWindow(GetDlgItem(hwnd, IDYES), SW_HIDE);
      else {
        SetDlgItemTextW(hwnd, IDYES, n.action.c_str());
        SetDlgItemTextW(hwnd, IDCANCEL, L"取消");
      }
      SetFocus(GetDlgItem(hwnd, IDCANCEL));
      return FALSE;
    }
    if (msg == WM_COMMAND && (LOWORD(w) == IDYES || LOWORD(w) == IDCANCEL)) {
      EndDialog(hwnd, LOWORD(w));
      return TRUE;
    }
    return FALSE;
  }
  bool show(HWND owner = nullptr) {
    return DialogBoxParamW(nullptr, MAKEINTRESOURCEW(115), owner, proc,
                           reinterpret_cast<LPARAM>(this)) == IDYES;
  }
};
struct Progress {
  HWND window = nullptr;
  ULONGLONG start = GetTickCount64();
  size_t current = 0, total = 0;
  std::wstring name;
  static INT_PTR CALLBACK proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (auto result = theme(hwnd, msg, w, l))
      return result;
    if (msg == WM_INITDIALOG) {
      SetWindowLongPtrW(hwnd, DWLP_USER, l);
      return TRUE;
    }
    if (msg == WM_DRAWITEM && w == 150) {
      auto self =
          reinterpret_cast<Progress *>(GetWindowLongPtrW(hwnd, DWLP_USER));
      auto &draw = *reinterpret_cast<DRAWITEMSTRUCT *>(l);
      RECT r = draw.rcItem;
      FillRect(draw.hDC, &r, background);
      box(draw.hDC, r, border, border, r.bottom);
      r.right = MulDiv(r.right, int(self->current), int(self->total));
      if (r.right)
        box(draw.hDC, r, accent, accent, r.bottom);
      return TRUE;
    }
    return msg == WM_CLOSE || msg == WM_COMMAND;
  }
  ULONGLONG lastPaint = 0;
  void update(const wchar_t *stage) {
    auto now = GetTickCount64();
    if (now - start < 350 || (window && now - lastPaint < 50))
      return;
    if (!window)
      window = CreateDialogParamW(nullptr, MAKEINTRESOURCEW(114), nullptr, proc,
                                  reinterpret_cast<LPARAM>(this));
    if (!window)
      return;
    lastPaint = now;
    MSG msg{};
    while (PeekMessageW(&msg, window, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    auto title = std::wstring(stage) + L"    " + std::to_wstring(current) +
                 L" / " + std::to_wstring(total);
    SetDlgItemTextW(window, 120, title.c_str());
    SetDlgItemTextW(window, 121, name.c_str());
    ShowWindow(window, SW_SHOWNOACTIVATE);
    RedrawWindow(window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
  }
  void close() {
    if (window)
      DestroyWindow(window);
    window = nullptr;
  }
  ~Progress() { close(); }
};
} // namespace ui
