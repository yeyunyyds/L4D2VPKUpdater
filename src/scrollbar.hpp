#pragma once
#include "theme.hpp"
#include <algorithm>
#include <commctrl.h>
#include <windowsx.h>

struct ProjectScroll {
  HWND list{}, bar{};
  int drag = -1, wheel = 0;
  bool multiline = false;
  int top() const {
    return int(SendMessageW(
        list, multiline ? EM_GETFIRSTVISIBLELINE : LB_GETTOPINDEX, 0, 0));
  }
  int pageSize(int height) const {
    if (!multiline)
      return std::max(
          1, height /
                 std::max(1, int(SendMessageW(list, LB_GETITEMHEIGHT, 0, 0))));
    RECT format{};
    SendMessageW(list, EM_GETRECT, 0, reinterpret_cast<LPARAM>(&format));
    auto dc = GetDC(list);
    auto old = SelectObject(
        dc, reinterpret_cast<HFONT>(SendMessageW(list, WM_GETFONT, 0, 0)));
    TEXTMETRICW tm{};
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, old);
    ReleaseDC(list, dc);
    return std::max(1, int(format.bottom - format.top) /
                           std::max(1, int(tm.tmHeight)));
  }
  static LRESULT CALLBACK editProc(HWND edit, UINT msg, WPARAM w, LPARAM l,
                                   UINT_PTR, DWORD_PTR data) {
    auto &scroll = *reinterpret_cast<ProjectScroll *>(data);
    if (msg == WM_MOUSEWHEEL) {
      scroll.turn(w);
      return 0;
    }
    auto result = DefSubclassProc(edit, msg, w, l);
    if (msg == WM_KEYDOWN || msg == WM_SIZE || msg == EM_LINESCROLL ||
        msg == EM_SCROLLCARET || msg == WM_VSCROLL || msg == WM_SETTEXT ||
        msg == WM_TIMER)
      InvalidateRect(scroll.bar, nullptr, FALSE);
    return result;
  }
  struct Metrics {
    int page, limit, height, travel, y;
  };
  Metrics metrics() const {
    RECT area{};
    GetClientRect(list, &area);
    int height = area.bottom;
    int count = int(
        SendMessageW(list, multiline ? EM_GETLINECOUNT : LB_GETCOUNT, 0, 0));
    int page = pageSize(height);
    int limit = std::max(0, count - page);
    int thumb =
        limit
            ? std::min(height, std::max(MulDiv(height, page, count),
                                        MulDiv(28, GetDpiForWindow(list), 96)))
            : height;
    return {page, limit, thumb, height - thumb,
            limit ? MulDiv(top(), height - thumb, limit) : 0};
  }
  void scroll(int row) {
    row = std::clamp(row, 0, metrics().limit);
    if (multiline)
      SendMessageW(list, EM_LINESCROLL, 0, row - top());
    else
      SendMessageW(list, LB_SETTOPINDEX, row, 0);
    InvalidateRect(bar, nullptr, FALSE);
  }
  void turn(WPARAM w) {
    UINT lines = 3;
    SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
    wheel += GET_WHEEL_DELTA_WPARAM(w);
    int steps = wheel / WHEEL_DELTA;
    wheel %= WHEEL_DELTA;
    if (steps)
      scroll(top() - steps * int(std::min(lines, UINT(metrics().page))));
  }
  static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l,
                               UINT_PTR, DWORD_PTR ptr) {
    auto &self = *reinterpret_cast<ProjectScroll *>(ptr);
    switch (msg) {
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps{};
      auto dc = BeginPaint(hwnd, &ps);
      RECT r{};
      GetClientRect(hwnd, &r);
      FillRect(dc, &r, ui::background);
      auto m = self.metrics();
      if (m.limit) {
        int inset = r.right / 4;
        r = {inset, m.y, r.right - inset, m.y + m.height};
        auto color = self.drag >= 0 ? ui::accent : ui::muted;
        ui::box(dc, r, color, color, r.right - r.left);
      }
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_MOUSEWHEEL:
      self.turn(w);
      return 0;
    case WM_LBUTTONDOWN: {
      auto m = self.metrics();
      int y = GET_Y_LPARAM(l);
      if (!m.limit)
        return 0;
      if (y < m.y || y >= m.y + m.height)
        self.scroll(self.top() + (y < m.y ? -m.page : m.page));
      else {
        self.drag = y - m.y;
        SetCapture(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    }
    case WM_MOUSEMOVE:
      if (self.drag >= 0) {
        auto m = self.metrics();
        if (m.travel)
          self.scroll(
              MulDiv(std::clamp(GET_Y_LPARAM(l) - self.drag, 0, m.travel),
                     m.limit, m.travel));
      }
      return 0;
    case WM_LBUTTONUP:
      if (GetCapture() == hwnd)
        ReleaseCapture();
      return 0;
    case WM_CAPTURECHANGED:
      self.drag = -1;
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }
    return DefSubclassProc(hwnd, msg, w, l);
  }
};
