#include "tray.h"
#include "ui/icon.h"

#include <gio/gio.h>

#include <array>
#include <string_view>

namespace aum {
namespace {
using namespace std::string_view_literals;
constexpr auto watcher = "org.kde.StatusNotifierWatcher";
constexpr auto watcherPath = "/StatusNotifierWatcher";
constexpr auto itemPath = "/StatusNotifierItem";
constexpr auto menuPath = "/MenuBar";
constexpr std::array actions{"", "Show usage", "Open window", "Exit"};

// StatusNotifierItem and the fixed DBusMenu tree use the same session
// connection. The desktop receives only the icon, title and commands.
constexpr auto interfaces = R"xml(
<node>
  <interface name="org.kde.StatusNotifierItem">
    <property name="Category" type="s" access="read"/>
    <property name="Id" type="s" access="read"/>
    <property name="Title" type="s" access="read"/>
    <property name="Status" type="s" access="read"/>
    <property name="WindowId" type="u" access="read"/>
    <property name="IconName" type="s" access="read"/>
    <property name="IconPixmap" type="a(iiay)" access="read"/>
    <property name="ItemIsMenu" type="b" access="read"/>
    <property name="Menu" type="o" access="read"/>
    <method name="Activate"><arg type="i"/><arg type="i"/></method>
    <method name="SecondaryActivate"><arg type="i"/><arg type="i"/></method>
    <method name="ContextMenu"><arg type="i"/><arg type="i"/></method>
    <method name="Scroll"><arg type="i"/><arg type="s"/></method>
  </interface>
  <interface name="com.canonical.dbusmenu">
    <property name="Version" type="u" access="read"/>
    <property name="TextDirection" type="s" access="read"/>
    <property name="Status" type="s" access="read"/>
    <method name="GetLayout">
      <arg type="i"/><arg type="i"/><arg type="as"/>
      <arg type="u" direction="out"/><arg type="(ia{sv}av)" direction="out"/>
    </method>
    <method name="GetGroupProperties">
      <arg type="ai"/><arg type="as"/><arg type="a(ia{sv})" direction="out"/>
    </method>
    <method name="GetProperty"><arg type="i"/><arg type="s"/><arg type="v" direction="out"/></method>
    <method name="Event"><arg type="i"/><arg type="s"/><arg type="v"/><arg type="u"/></method>
    <method name="EventGroup"><arg type="a(isvu)"/><arg type="ai" direction="out"/></method>
    <method name="AboutToShow"><arg type="i"/><arg type="b" direction="out"/></method>
    <method name="AboutToShowGroup">
      <arg type="ai"/><arg type="ai" direction="out"/><arg type="ai" direction="out"/>
    </method>
  </interface>
</node>)xml";

GVariant* property(GDBusConnection*, const char*, const char* path, const char*,
                   const char* key, GError**, gpointer) {
    const std::string_view name(key);
    if (name == "Version") return g_variant_new_uint32(3);
    if (name == "TextDirection") return g_variant_new_string("ltr");
    if (name == "Category") return g_variant_new_string("ApplicationStatus");
    if (name == "Id") return g_variant_new_string("agent-usage-monitor");
    if (name == "Title") return g_variant_new_string("Agent Usage Monitor");
    if (name == "Status") return g_variant_new_string(path == std::string_view(menuPath) ? "normal" : "Active");
    if (name == "WindowId") return g_variant_new_uint32(0);
    if (name == "ItemIsMenu") return g_variant_new_boolean(false);
    if (name == "Menu") return g_variant_new_object_path(menuPath);
    if (name == "IconPixmap") {
        auto pixels = iconPixels;
        for (auto& pixel : pixels) {
            pixel = GUINT32_TO_BE(pixel);
        }
        auto* bytes = g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, pixels.data(), sizeof(pixels), 1);
        GVariantBuilder images;
        g_variant_builder_init(&images, G_VARIANT_TYPE("a(iiay)"));
        g_variant_builder_add(&images, "(ii@ay)", iconSize, iconSize, bytes);
        return g_variant_builder_end(&images);
    }
    return g_variant_new_string("");
}

bool known(int id) {
    return id >= 0 && id < static_cast<int>(actions.size());
}

GVariant* attributes(int id) {
    GVariantBuilder props;
    g_variant_builder_init(&props, G_VARIANT_TYPE_VARDICT);
    if (id == 0) {
        g_variant_builder_add(&props, "{sv}", "children-display", g_variant_new_string("submenu"));
    } else if (known(id)) {
        g_variant_builder_add(&props, "{sv}", "label", g_variant_new_string(actions[id]));
        g_variant_builder_add(&props, "{sv}", "enabled", g_variant_new_boolean(true));
        g_variant_builder_add(&props, "{sv}", "visible", g_variant_new_boolean(true));
    }
    return g_variant_builder_end(&props);
}

GVariant* layout(int id, int depth) {
    GVariantBuilder children;
    g_variant_builder_init(&children, G_VARIANT_TYPE("av"));
    if (id == 0 && depth != 0) {
        for (int i = 1; known(i); ++i) {
            g_variant_builder_add(&children, "v", layout(i, 0));
        }
    }
    return g_variant_new("(i@a{sv}av)", id, attributes(id), &children);
}

void event(TrayEvents& target, GVariant* args) {
    gint32 id;
    const char* name;
    g_variant_get_child(args, 0, "i", &id);
    g_variant_get_child(args, 1, "&s", &name);
    if (name != "clicked"sv) return;
    switch (id) {
    case 1: target.showWidget(); break;
    case 2: target.open(); break;
    case 3: target.quit(); break;
    }
}

void method(GDBusConnection*, const char*, const char*, const char*, const char* member,
            GVariant* args, GDBusMethodInvocation* call, gpointer data) {
    auto& target = *static_cast<TrayEvents*>(data);
    const std::string_view name(member);
    // This menu has four IDs including the root. Limit repeated IDs and
    // actions before allocating a reply or triggering any window changes.
    if (name == "GetGroupProperties" || name == "EventGroup") {
        auto* batch = g_variant_get_child_value(args, 0);
        const auto count = g_variant_n_children(batch);
        g_variant_unref(batch);
        if (count > 64) {
            g_dbus_method_invocation_return_dbus_error(call, "org.freedesktop.DBus.Error.LimitsExceeded",
                                                       "Menu request is too large");
            return;
        }
    }
    GVariant* response = nullptr;
    if (name == "Activate") {
        target.showWidget();
    } else if (name == "SecondaryActivate" || name == "ContextMenu") {
        target.open();
    } else if (name == "GetLayout") {
        gint32 id, depth;
        g_variant_get_child(args, 0, "i", &id);
        g_variant_get_child(args, 1, "i", &depth);
        response = g_variant_new("(u@(ia{sv}av))", 1u, layout(id, depth));
    } else if (name == "GetGroupProperties") {
        GVariantBuilder result;
        g_variant_builder_init(&result, G_VARIANT_TYPE("a(ia{sv})"));
        auto* ids = g_variant_get_child_value(args, 0);
        if (!g_variant_n_children(ids)) {
            for (int id = 0; known(id); ++id) {
                g_variant_builder_add(&result, "(i@a{sv})", id, attributes(id));
            }
        } else {
            GVariantIter iter;
            g_variant_iter_init(&iter, ids);
            gint32 id;
            while (g_variant_iter_next(&iter, "i", &id)) {
                if (known(id)) g_variant_builder_add(&result, "(i@a{sv})", id, attributes(id));
            }
        }
        g_variant_unref(ids);
        response = g_variant_new("(a(ia{sv}))", &result);
    } else if (name == "GetProperty") {
        gint32 id;
        const char* key;
        g_variant_get(args, "(i&s)", &id, &key);
        auto* props = g_variant_ref_sink(attributes(id));
        auto* value = g_variant_lookup_value(props, key, nullptr);
        g_variant_unref(props);
        if (!value) {
            g_dbus_method_invocation_return_dbus_error(call, "com.canonical.dbusmenu.Error.UnknownProperty",
                                                       "Unknown property");
            return;
        }
        response = g_variant_new("(v)", value);
        g_variant_unref(value);
    } else if (name == "AboutToShow") {
        response = g_variant_new("(b)", false);
    } else if (name == "AboutToShowGroup") {
        response = g_variant_new("(aiai)", nullptr, nullptr);
    } else if (name == "Event") {
        event(target, args);
    } else if (name == "EventGroup") {
        auto* group = g_variant_get_child_value(args, 0);
        GVariantIter iter;
        g_variant_iter_init(&iter, group);
        while (auto* entry = g_variant_iter_next_value(&iter)) {
            event(target, entry);
            g_variant_unref(entry);
        }
        g_variant_unref(group);
        response = g_variant_new("(ai)", nullptr);
    }
    g_dbus_method_invocation_return_value(call, response);
}

// Replacing a watcher invalidates every pending callback for its previous owner.
struct Registration : std::enable_shared_from_this<Registration> {
    using Weak = std::weak_ptr<Registration>;
    TrayEvents& target;
    GDBusConnection* bus;
    guint item{}, menu{}, signals{};
    bool probing{}, probePending{};

    Registration(TrayEvents& listener, GDBusConnection* connection)
        : target(listener), bus(G_DBUS_CONNECTION(g_object_ref(connection))) {}

    ~Registration() {
        if (signals) g_dbus_connection_signal_unsubscribe(bus, signals);
        if (item) g_dbus_connection_unregister_object(bus, item);
        if (menu) g_dbus_connection_unregister_object(bus, menu);
        g_object_unref(bus);
    }

    void start() {
        static const GDBusInterfaceVTable table{method, property, nullptr, {}};
        auto* node = g_dbus_node_info_new_for_xml(interfaces, nullptr);
        if (node) {
            item = g_dbus_connection_register_object(bus, itemPath, node->interfaces[0], &table,
                                                     &target, nullptr, nullptr);
            menu = g_dbus_connection_register_object(bus, menuPath, node->interfaces[1], &table,
                                                     &target, nullptr, nullptr);
            g_dbus_node_info_unref(node);
        }
        if (!menu || !item) {
            target.trayChanged(false);
            return;
        }
        g_dbus_connection_call(bus, watcher, watcherPath, watcher, "RegisterStatusNotifierItem",
            g_variant_new("(s)", itemPath), G_VARIANT_TYPE_UNIT, G_DBUS_CALL_FLAGS_NO_AUTO_START,
            2000, nullptr, [](GObject* source, GAsyncResult* result, gpointer data) {
                std::unique_ptr<Weak> weak(static_cast<Weak*>(data));
                auto* reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, nullptr);
                if (auto self = weak->lock()) {
                    if (reply) self->watchHost();
                    else self->target.trayChanged(false);
                }
                if (reply) g_variant_unref(reply);
            }, new Weak(weak_from_this()));
    }

    void watchHost() {
        signals = g_dbus_connection_signal_subscribe(bus, watcher, watcher, nullptr, watcherPath,
            nullptr, G_DBUS_SIGNAL_FLAGS_NONE, [](GDBusConnection*, const char*, const char*, const char*,
                    const char* signal, GVariant*, gpointer data) {
                if (signal == "StatusNotifierHostRegistered"sv || signal == "StatusNotifierHostUnregistered"sv) {
                    if (auto self = static_cast<Weak*>(data)->lock()) self->probe();
                }
            }, new Weak(weak_from_this()), [](gpointer data) { delete static_cast<Weak*>(data); });
        probe();
    }

    void probe() {
        if (probing) {
            probePending = true;
            return;
        }
        probing = true;
        g_dbus_connection_call(bus, watcher, watcherPath, "org.freedesktop.DBus.Properties", "Get",
            g_variant_new("(ss)", watcher, "IsStatusNotifierHostRegistered"), G_VARIANT_TYPE("(v)"),
            G_DBUS_CALL_FLAGS_NO_AUTO_START, 2000, nullptr,
            [](GObject* source, GAsyncResult* result, gpointer data) {
                std::unique_ptr<Weak> weak(static_cast<Weak*>(data));
                auto* reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, nullptr);
                bool available = false;
                if (reply) {
                    GVariant* value = nullptr;
                    g_variant_get(reply, "(v)", &value);
                    available = g_variant_is_of_type(value, G_VARIANT_TYPE_BOOLEAN) && g_variant_get_boolean(value);
                    g_variant_unref(value);
                    g_variant_unref(reply);
                }
                if (auto self = weak->lock()) {
                    self->probing = false;
                    self->target.trayChanged(available);
                    if (self->probePending) {
                        self->probePending = false;
                        self->probe();
                    }
                }
            }, new Weak(weak_from_this()));
    }
};

class LinuxTray final : public Tray {
    TrayEvents& target_;
    std::shared_ptr<Registration> registration_;
    guint watch_;
public:
    explicit LinuxTray(TrayEvents& target) : target_(target) {
        watch_ = g_bus_watch_name(G_BUS_TYPE_SESSION, watcher, G_BUS_NAME_WATCHER_FLAGS_NONE,
            [](GDBusConnection* connection, const char*, const char*, gpointer data) {
                auto& tray = *static_cast<LinuxTray*>(data);
                tray.registration_ = std::make_shared<Registration>(tray.target_, connection);
                tray.registration_->start();
            }, [](GDBusConnection*, const char*, gpointer data) {
                auto& tray = *static_cast<LinuxTray*>(data);
                tray.registration_.reset();
                tray.target_.trayChanged(false);
            }, this, nullptr);
    }
    ~LinuxTray() override { g_bus_unwatch_name(watch_); }
};
} // namespace

std::unique_ptr<Tray> watchTray(TrayEvents& events) {
    return std::make_unique<LinuxTray>(events);
}
} // namespace aum
