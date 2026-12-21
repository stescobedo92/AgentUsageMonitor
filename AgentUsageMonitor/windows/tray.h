#pragma once

#include <windows.h>
#include <shellapi.h>

namespace aum {

enum class Action { none, widget, open, quit };

class Tray {
public:
    static constexpr UINT notification = WM_APP + 1;
    const UINT recreated = RegisterWindowMessageW(L"TaskbarCreated");

    Tray() = default;
    Tray(const Tray&) = delete;
    Tray& operator=(const Tray&) = delete;
    ~Tray();

    void attach(HWND window);
    void detach();
    bool available() const { return active_; }
    Action handle(WPARAM position, LPARAM event) const;
    void showWidget(HWND widget, int contentHeight = 0) const;

private:
    NOTIFYICONDATAW data_{};
    bool active_ = false;
    bool modern_ = false;
};

} // namespace aum
