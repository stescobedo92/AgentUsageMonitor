#pragma once

#include <memory>

namespace aum {

struct TrayEvents {
    virtual ~TrayEvents() = default;
    virtual void trayChanged(bool available) = 0;
    virtual void showWidget() = 0;
    virtual void open() = 0;
    virtual void quit() = 0;
};

struct Tray {
    virtual ~Tray() = default;
};

std::unique_ptr<Tray> watchTray(TrayEvents& events);

} // namespace aum
