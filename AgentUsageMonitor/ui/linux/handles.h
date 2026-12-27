#pragma once

#include "platform/resource.h"

#include <gio/gio.h>

#include <memory>

namespace aum {

// One reference to a GObject. Widgets are not wrapped because their parent owns them.
template<typename T>
using Object = Unique<Closing<T*, g_object_unref>>;
using Variant = Unique<Closing<GVariant*, g_variant_unref>>;
using NodeInfo = Unique<Closing<GDBusNodeInfo*, g_dbus_node_info_unref>>;
using Source = Unique<Closing<guint, g_source_remove>>;

// Hands an object to a C callback, which must take it back exactly once.
template<typename T>
[[nodiscard]] gpointer lend(T value) {
    return std::make_unique<T>(std::move(value)).release();
}
template<typename T>
[[nodiscard]] std::unique_ptr<T> takeBack(gpointer data) noexcept {
    return std::unique_ptr<T>(static_cast<T*>(data));
}

} // namespace aum
