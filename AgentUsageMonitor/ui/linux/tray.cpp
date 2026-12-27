#include "tray.h"
#include "handles.h"
#include "platform/error.h"
#include "ui/icon.h"

#include <array>
#include <string_view>

namespace aum {
namespace {
using namespace std::string_view_literals;
constexpr auto watcher = "org.kde.StatusNotifierWatcher";
constexpr auto watcherPath = "/StatusNotifierWatcher";
constexpr auto itemInterface = "org.kde.StatusNotifierItem";
constexpr auto menuInterface = "com.canonical.dbusmenu";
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
    gint32 id = 0;
    const char* name = nullptr;
    g_variant_get_child(args, 0, "i", &id);
    g_variant_get_child(args, 1, "&s", &name);
    if (name != "clicked"sv) return;
    switch (id) {
    case 1: target.showWidget(); break;
    case 2: target.open(); break;
    case 3: target.quit(); break;
    default: break;
    }
}

void method(GDBusConnection*, const char*, const char*, const char*, const char* member,
            GVariant* args, GDBusMethodInvocation* call, gpointer data) {
    auto& target = *static_cast<TrayEvents*>(data);
    const std::string_view name(member);
    // This menu has four IDs including the root. Limit repeated IDs and
    // actions before allocating a reply or triggering any window changes.
    if (name == "GetGroupProperties" || name == "EventGroup") {
        const Variant batch(g_variant_get_child_value(args, 0));
        if (g_variant_n_children(batch.get()) > 64) {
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
        gint32 id = 0;
        gint32 depth = 0;
        g_variant_get_child(args, 0, "i", &id);
        g_variant_get_child(args, 1, "i", &depth);
        response = g_variant_new("(u@(ia{sv}av))", 1u, layout(id, depth));
    } else if (name == "GetGroupProperties") {
        GVariantBuilder result;
        g_variant_builder_init(&result, G_VARIANT_TYPE("a(ia{sv})"));
        const Variant ids(g_variant_get_child_value(args, 0));
        if (!g_variant_n_children(ids.get())) {
            for (int id = 0; known(id); ++id) {
                g_variant_builder_add(&result, "(i@a{sv})", id, attributes(id));
            }
        } else {
            GVariantIter iter;
            g_variant_iter_init(&iter, ids.get());
            gint32 id = 0;
            while (g_variant_iter_next(&iter, "i", &id)) {
                if (known(id)) g_variant_builder_add(&result, "(i@a{sv})", id, attributes(id));
            }
        }
        response = g_variant_new("(a(ia{sv}))", &result);
    } else if (name == "GetProperty") {
        gint32 id = 0;
        const char* key = nullptr;
        g_variant_get(args, "(i&s)", &id, &key);
        const Variant props(g_variant_ref_sink(attributes(id)));
        const Variant value(g_variant_lookup_value(props.get(), key, nullptr));
        if (!value) {
            g_dbus_method_invocation_return_dbus_error(call, "com.canonical.dbusmenu.Error.UnknownProperty",
                                                       "Unknown property");
            return;
        }
        response = g_variant_new("(v)", value.get());
    } else if (name == "AboutToShow") {
        response = g_variant_new("(b)", false);
    } else if (name == "AboutToShowGroup") {
        response = g_variant_new("(aiai)", nullptr, nullptr);
    } else if (name == "Event") {
        event(target, args);
    } else if (name == "EventGroup") {
        const Variant group(g_variant_get_child_value(args, 0));
        GVariantIter iter;
        g_variant_iter_init(&iter, group.get());
        while (const Variant entry{g_variant_iter_next_value(&iter)}) event(target, entry.get());
        response = g_variant_new("(ai)", nullptr);
    }
    g_dbus_method_invocation_return_value(call, response);
}

GVariant* finish(GObject* source, GAsyncResult* result) {
    return g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, nullptr);
}

// Replacing a watcher invalidates every pending callback for its previous owner. Shared
// ownership exists only so that those callbacks can hold weak references.
class Registration : public std::enable_shared_from_this<Registration> {
public:
    Registration(TrayEvents& listener, GDBusConnection* connection)
        : target_(&listener), bus_(G_DBUS_CONNECTION(g_object_ref(connection))) {}
    Registration(const Registration&) = delete;
    Registration& operator=(const Registration&) = delete;
    Registration(Registration&&) = delete;
    Registration& operator=(Registration&&) = delete;

    ~Registration() {
        if (signals_) g_dbus_connection_signal_unsubscribe(bus_.get(), signals_);
        if (item_) g_dbus_connection_unregister_object(bus_.get(), item_);
        if (menu_) g_dbus_connection_unregister_object(bus_.get(), menu_);
    }

    void start() {
        static const GDBusInterfaceVTable table{method, property, nullptr, {}};
        const NodeInfo node(g_dbus_node_info_new_for_xml(interfaces, nullptr));
        if (node) {
            item_ = g_dbus_connection_register_object(bus_.get(), itemPath,
                                                      g_dbus_node_info_lookup_interface(node.get(), itemInterface), &table,
                                                      target_, nullptr, nullptr);
            menu_ = g_dbus_connection_register_object(bus_.get(), menuPath,
                                                      g_dbus_node_info_lookup_interface(node.get(), menuInterface), &table,
                                                      target_, nullptr, nullptr);
        }
        if (!menu_ || !item_) {
            target_->trayChanged(false);
            return;
        }
        g_dbus_connection_call(bus_.get(), watcher, watcherPath, watcher, "RegisterStatusNotifierItem",
            g_variant_new("(s)", itemPath), G_VARIANT_TYPE_UNIT, G_DBUS_CALL_FLAGS_NO_AUTO_START,
            2000, nullptr, [](GObject* source, GAsyncResult* result, gpointer data) {
                const auto weak = takeBack<Weak>(data);
                const Variant reply(finish(source, result));
                if (const auto self = weak->lock()) self->registered(static_cast<bool>(reply));
            }, lend<Weak>(weak_from_this()));
    }

private:
    using Weak = std::weak_ptr<Registration>;
    TrayEvents* target_;
    Object<GDBusConnection> bus_;
    guint item_{}, menu_{}, signals_{};
    bool probing_{}, probePending_{};

    // Called from C, like every function below. A failure means that no icon is shown.
    void registered(bool accepted) noexcept {
        contain("tray registration", [&] {
            if (accepted) watchHost();
            else target_->trayChanged(false);
        }, [this] { target_->trayChanged(false); });
    }

    void watchHost() {
        signals_ = g_dbus_connection_signal_subscribe(bus_.get(), watcher, watcher, nullptr, watcherPath,
            nullptr, G_DBUS_SIGNAL_FLAGS_NONE, [](GDBusConnection*, const char*, const char*, const char*,
                    const char* signal, GVariant*, gpointer data) {
                if (signal != "StatusNotifierHostRegistered"sv && signal != "StatusNotifierHostUnregistered"sv) return;
                if (const auto self = static_cast<Weak*>(data)->lock()) self->hostChanged();
            }, lend<Weak>(weak_from_this()), [](gpointer data) { static_cast<void>(takeBack<Weak>(data)); });
        probe();
    }

    void hostChanged() noexcept {
        contain("tray host", [this] { probe(); }, [this] { target_->trayChanged(false); });
    }

    void probe() {
        if (probing_) {
            probePending_ = true;
            return;
        }
        auto weak = lend<Weak>(weak_from_this());
        probing_ = true;
        g_dbus_connection_call(bus_.get(), watcher, watcherPath, "org.freedesktop.DBus.Properties", "Get",
            g_variant_new("(ss)", watcher, "IsStatusNotifierHostRegistered"), G_VARIANT_TYPE("(v)"),
            G_DBUS_CALL_FLAGS_NO_AUTO_START, 2000, nullptr,
            [](GObject* source, GAsyncResult* result, gpointer data) {
                const auto owner = takeBack<Weak>(data);
                const Variant reply(finish(source, result));
                bool available = false;
                if (reply) {
                    const Variant boxed(g_variant_get_child_value(reply.get(), 0));
                    const Variant value(g_variant_get_variant(boxed.get()));
                    available = g_variant_is_of_type(value.get(), G_VARIANT_TYPE_BOOLEAN) &&
                                g_variant_get_boolean(value.get());
                }
                if (const auto self = owner->lock()) self->probed(available);
            }, weak);
    }

    void probed(bool available) noexcept {
        probing_ = false;
        target_->trayChanged(available);
        if (std::exchange(probePending_, false)) hostChanged();
    }
};

class LinuxTray final : public Tray {
public:
    explicit LinuxTray(TrayEvents& target)
        : target_(&target),
          watch_(g_bus_watch_name(G_BUS_TYPE_SESSION, watcher, G_BUS_NAME_WATCHER_FLAGS_NONE,
              [](GDBusConnection* connection, const char*, const char*, gpointer data) {
                  static_cast<LinuxTray*>(data)->appeared(connection);
              }, [](GDBusConnection*, const char*, gpointer data) {
                  static_cast<LinuxTray*>(data)->vanished();
              }, this, nullptr)) {}

private:
    TrayEvents* target_;
    std::shared_ptr<Registration> registration_;
    // Last, so that no callback arrives while the other members are destroyed.
    Unique<Closing<guint, g_bus_unwatch_name>> watch_;

    void appeared(GDBusConnection* connection) noexcept {
        contain("tray service", [&] {
            registration_ = std::make_shared<Registration>(*target_, connection);
            registration_->start();
        }, [this] { vanished(); });
    }

    void vanished() noexcept {
        registration_.reset();
        target_->trayChanged(false);
    }
};
} // namespace

std::unique_ptr<Tray> watchTray(TrayEvents& events) {
    return std::make_unique<LinuxTray>(events);
}
} // namespace aum
