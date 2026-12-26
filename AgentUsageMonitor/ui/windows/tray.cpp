#include "tray.h"
#include "ui/icon.h"

#include <windowsx.h>

#include <algorithm>
#include <cstring>

namespace aum {
namespace {

HICON makeIcon() {
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = iconSize;
    info.bmiHeader.biHeight = -iconSize;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    const auto image = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!image) {
        return nullptr;
    }
    std::memcpy(bits, iconPixels.data(), sizeof(iconPixels));
    const auto mask = CreateBitmap(iconSize, iconSize, 1, 1, nullptr);
    ICONINFO icon{TRUE, 0, 0, mask, image};
    const auto result = mask ? CreateIconIndirect(&icon) : nullptr;
    DeleteObject(image);
    if (mask) {
        DeleteObject(mask);
    }
    return result;
}

} // namespace

Tray::~Tray() {
    detach();
    if (data_.hIcon) {
        DestroyIcon(data_.hIcon);
    }
}

void Tray::detach() {
    if (active_) {
        Shell_NotifyIconW(NIM_DELETE, &data_);
        active_ = false;
    }
}

void Tray::attach(HWND window) {
    detach();
    if (!data_.hIcon) {
        data_.hIcon = makeIcon();
        SendMessageW(window, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(data_.hIcon));
        SendMessageW(window, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(data_.hIcon));
    }
    data_.cbSize = sizeof(data_);
    data_.hWnd = window;
    data_.uID = 1;
    data_.uCallbackMessage = notification;
    data_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    wcscpy_s(data_.szTip, L"Agent Usage Monitor");
    active_ = data_.hIcon && Shell_NotifyIconW(NIM_ADD, &data_);
    data_.uVersion = NOTIFYICON_VERSION_4;
    modern_ = active_ && Shell_NotifyIconW(NIM_SETVERSION, &data_);
}

Action Tray::handle(WPARAM position, LPARAM event) const {
    if (!active_) {
        return Action::none;
    }
    const auto code = LOWORD(event);
    if (code == NIN_SELECT || code == NIN_KEYSELECT || (!modern_ && code == WM_LBUTTONUP)) {
        return Action::widget;
    }
    if (code != (modern_ ? WM_CONTEXTMENU : WM_RBUTTONUP)) {
        return Action::none;
    }

    POINT point{GET_X_LPARAM(position), GET_Y_LPARAM(position)};
    if (!modern_ || (point.x == -1 && point.y == -1)) {
        GetCursorPos(&point);
    }
    const HMENU menu = CreatePopupMenu();
    if (!menu) {
        return Action::open;
    }
    AppendMenuW(menu, MF_STRING, 3, L"&Show usage");
    AppendMenuW(menu, MF_STRING, 1, L"&Open window");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 2, L"E&xit");
    SetMenuDefaultItem(menu, 3, FALSE);
    SetForegroundWindow(data_.hWnd);
    const int command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                                       point.x, point.y, 0, data_.hWnd, nullptr);
    PostMessageW(data_.hWnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
    if (command == 1) {
        return Action::open;
    }
    if (command == 3) {
        return Action::widget;
    }
    return command == 2 ? Action::quit : Action::none;
}

void Tray::showWidget(HWND widget, int contentHeight) const {
    NOTIFYICONIDENTIFIER id{};
    id.cbSize = sizeof(id);
    id.hWnd = data_.hWnd;
    id.uID = data_.uID;
    RECT anchor{};
    if (FAILED(Shell_NotifyIconGetRect(&id, &anchor)) || IsRectEmpty(&anchor)) {
        POINT cursor{};
        GetCursorPos(&cursor);
        anchor = {cursor.x, cursor.y, cursor.x + 1, cursor.y + 1};
    }
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST), &info)) {
        if (!contentHeight) ShowWindow(widget, SW_SHOW);
        return;
    }
    const auto& work = info.rcWork;
    RECT bounds{};
    GetWindowRect(widget, &bounds);
    const auto width = std::min(bounds.right - bounds.left, work.right - work.left);
    auto height = std::min(bounds.bottom - bounds.top, work.bottom - work.top);
    if (contentHeight > 0) {
        RECT client{};
        GetClientRect(widget, &client);
        const auto frame = bounds.bottom - bounds.top - client.bottom;
        const auto maximum = std::min<int>(MulDiv(710, GetDpiForWindow(widget), 96),
                                           (work.bottom - work.top) * 85 / 100);
        height = std::min<LONG>(contentHeight + frame, maximum);
    }
    const auto x = std::clamp((anchor.left + anchor.right - width) / 2, work.left, work.right - width);
    const auto top = anchor.top - height - 6;
    const auto y = std::clamp(top < work.top ? anchor.bottom + 6 : top, work.top, work.bottom - height);
    const UINT flags = contentHeight > 0 ? SWP_NOACTIVATE | SWP_NOZORDER : SWP_SHOWWINDOW;
    SetWindowPos(widget, HWND_TOPMOST, x, y, width, height, flags);
    if (!contentHeight) {
        SetForegroundWindow(widget);
    }
}

} // namespace aum
