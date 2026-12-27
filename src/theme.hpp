#pragma once
#include <string>
#include <windows.h>

namespace ui {
constexpr COLORREF ink = RGB(25, 43, 55), muted = RGB(81, 102, 116),
                   accent = RGB(0, 105, 94), mint = RGB(225, 246, 240),
                   white = RGB(255, 255, 255), border = RGB(210, 222, 227);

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

inline void button(const DRAWITEMSTRUCT &item) {
  auto dc = item.hDC;
  auto r = item.rcItem;
  bool primary = item.CtlID == IDOK;
  bool off = item.itemState & ODS_DISABLED;
  bool pressed = item.itemState & ODS_SELECTED;
  int unit = (r.bottom - r.top) / 4;
  auto fill = off       ? RGB(240, 244, 245)
              : primary ? (pressed ? RGB(0, 76, 68) : accent)
              : pressed ? mint
                        : white;
  box(dc, r, fill, primary ? fill : border, unit);
  wchar_t label[128]{};
  GetWindowTextW(item.hwndItem, label, 128);
  text(dc, r, label,
       off       ? RGB(114, 128, 137)
       : primary ? white
                 : ink,
       DT_CENTER);
  if (item.itemState & ODS_FOCUS) {
    InflateRect(&r, -3, -3);
    DrawFocusRect(dc, &r);
  }
}

inline INT_PTR theme(HWND window, UINT msg, WPARAM w, LPARAM l) {
  if (msg == WM_INITDIALOG) {
    auto title = font(window, 155);
    SendDlgItemMessageW(window, 120, WM_SETFONT,
                        reinterpret_cast<WPARAM>(title), TRUE);
  }
  if (msg == WM_DESTROY) {
    auto title = SendDlgItemMessageW(window, 120, WM_GETFONT, 0, 0);
    if (title != SendMessageW(window, WM_GETFONT, 0, 0))
      DeleteObject(reinterpret_cast<HFONT>(title));
  }
  if (msg == WM_CTLCOLORDLG || msg == WM_CTLCOLORSTATIC ||
      msg == WM_CTLCOLORLISTBOX) {
    auto dc = reinterpret_cast<HDC>(w);
    SetBkColor(dc, white);
    SetTextColor(dc, msg == WM_CTLCOLORSTATIC &&
                             GetDlgCtrlID(reinterpret_cast<HWND>(l)) == 120
                         ? ink
                         : muted);
    return reinterpret_cast<INT_PTR>(GetStockObject(WHITE_BRUSH));
  }
  if (msg == WM_DRAWITEM) {
    auto &item = *reinterpret_cast<DRAWITEMSTRUCT *>(l);
    if (item.CtlType == ODT_BUTTON) {
      button(item);
      return TRUE;
    }
  }
  return FALSE;
}
} // namespace ui
