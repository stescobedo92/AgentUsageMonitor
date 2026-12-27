#pragma once

#include <memory>

namespace aum {

// Called from D-Bus callbacks, so an implementation handles its own failures.
class TrayEvents {
public:
    TrayEvents() = default;
    TrayEvents(const TrayEvents&) = delete;
    TrayEvents& operator=(const TrayEvents&) = delete;
    TrayEvents(TrayEvents&&) = delete;
    TrayEvents& operator=(TrayEvents&&) = delete;
    virtual ~TrayEvents() = default;
    virtual void trayChanged(bool available) noexcept = 0;
    virtual void showWidget() noexcept = 0;
    virtual void open() noexcept = 0;
    virtual void quit() noexcept = 0;
};

class Tray {
public:
    Tray() = default;
    Tray(const Tray&) = delete;
    Tray& operator=(const Tray&) = delete;
    Tray(Tray&&) = delete;
    Tray& operator=(Tray&&) = delete;
    virtual ~Tray() = default;
};

// Follows the tray service of the session until the result is destroyed. `events` must live
// longer. Throws only std::bad_alloc.
[[nodiscard]] std::unique_ptr<Tray> watchTray(TrayEvents& events);

} // namespace aum
