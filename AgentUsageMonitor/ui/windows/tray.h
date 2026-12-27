#pragma once

#include "handles.h"

#include <shellapi.h>

namespace aum {

enum class Action { none, widget, open, quit };

// The icon in the notification area. Use it from the thread that owns the window. Never throws.
class Tray {
public:
    static constexpr UINT notification = WM_APP + 1;
    const UINT recreated = RegisterWindowMessageW(L"TaskbarCreated");

    Tray() = default;
    Tray(const Tray&) = delete;
    Tray& operator=(const Tray&) = delete;
    Tray(Tray&&) = delete;
    Tray& operator=(Tray&&) = delete;
    ~Tray();

    void attach(HWND window);
    void detach();
    [[nodiscard]] bool available() const { return active_; }
    [[nodiscard]] Action handle(WPARAM position, LPARAM event) const;
    void showWidget(HWND widget, int contentHeight = 0) const;

private:
    Icon icon_;
    NOTIFYICONDATAW data_{};
    bool active_ = false;
    bool modern_ = false;
};

} // namespace aum
