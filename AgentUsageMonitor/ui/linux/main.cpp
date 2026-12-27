#include "handles.h"
#include "platform/error.h"
#include "tray.h"
#include "ui/live.h"
#include "ui/updates.h"

#include <gtk/gtk.h>

#include <utility>

namespace {
using namespace aum;

GtkWidget* label(const char* text, float alignment = 0) {
    auto* widget = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(widget), alignment);
    gtk_label_set_wrap(GTK_LABEL(widget), true);
    return widget;
}

void append(GtkWidget* box, GtkWidget* child) {
    gtk_box_append(GTK_BOX(box), child);
}

void margins(GtkWidget* widget, int amount) {
    gtk_widget_set_margin_top(widget, amount);
    gtk_widget_set_margin_bottom(widget, amount);
    gtk_widget_set_margin_start(widget, amount);
    gtk_widget_set_margin_end(widget, amount);
}

struct View {
    GtkWindow* window{};
    GtkWidget* refresh{};
    GtkWidget* summary{};
    GtkWidget* content{};
    // The labels of each row, in the order of the report.
    struct Cells {
        GtkWidget* amount{};
        GtkWidget* unit{};
    };
    std::vector<Cells> cells;
    std::optional<Report> shown;

    // Changes only the texts that differ. The windows keep their position and focus.
    void update(const Report& report, const Report& before) const {
        auto cell = cells.begin();
        for (auto i = 0uz; i < report.sections.size(); ++i) {
            for (auto j = 0uz; j < report.sections[i].rows.size(); ++j, ++cell) {
                const auto& row = report.sections[i].rows[j];
                const auto& old = before.sections[i].rows[j];
                if (row.amount != old.amount) gtk_label_set_text(GTK_LABEL(cell->amount), row.amount.c_str());
                if (row.unit != old.unit && cell->unit) gtk_label_set_text(GTK_LABEL(cell->unit), row.unit.c_str());
            }
        }
    }

    void display(const Report& report, bool compact) {
        gtk_label_set_text(GTK_LABEL(summary), report.summary.c_str());
        gtk_widget_set_visible(summary, !compact || report.sections.empty() || report.sections.back().live);
        // Empty after a failure, so the next report builds every row again.
        const auto before = std::exchange(shown, std::nullopt);
        if (before && sameLayout(*before, report)) {
            update(report, *before);
            shown = report;
            return;
        }
        cells.clear();
        while (auto* child = gtk_widget_get_first_child(content)) {
            gtk_box_remove(GTK_BOX(content), child);
        }
        for (const auto& section : report.sections) {
            auto* title = label(section.heading(compact).c_str());
            gtk_widget_add_css_class(title, "heading");
            append(content, title);
            auto* list = gtk_list_box_new();
            gtk_list_box_set_selection_mode(GTK_LIST_BOX(list), GTK_SELECTION_NONE);
            gtk_list_box_set_show_separators(GTK_LIST_BOX(list), true);
            gtk_widget_add_css_class(list, "boxed-list");
            for (const auto& item : section.rows) {
                auto* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
                margins(row, compact ? 4 : 8);
                auto* metric = label(item.metric.c_str());
                gtk_widget_set_hexpand(metric, true);
                append(row, metric);
                auto* value = label(item.amount.c_str(), 1);
                gtk_label_set_selectable(GTK_LABEL(value), true);
                gtk_widget_add_css_class(value, "numeric");
                append(row, value);
                GtkWidget* unit = nullptr;
                if (!item.unit.empty()) {
                    unit = label(item.unit.c_str());
                    gtk_label_set_width_chars(GTK_LABEL(unit), 11);
                    gtk_widget_add_css_class(unit, "dim-label");
                    append(row, unit);
                }
                cells.push_back({value, unit});
                gtk_list_box_append(GTK_LIST_BOX(list), row);
            }
            gtk_widget_set_margin_bottom(list, compact ? 4 : 10);
            append(content, list);
        }
        shown = report;
    }
};

class Monitor final : public TrayEvents {
public:
    void activate(GtkApplication* app) noexcept {
        if (app_) {
            open();
            return;
        }
        app_ = app;
        create(full_, false);
        create(widget_, true);
        contain("system tray", [this] { tray_ = watchTray(*this); }, [this] { trayChanged(false); });
    }

    void trayChanged(bool available) noexcept override {
        hasTray_ = available;
        gtk_label_set_text(GTK_LABEL(status_), available
            ? "Closing this window keeps the app in the system tray."
            : "System tray unavailable in this session. Closing the window exits the app.");
        if (!available) {
            open();
        }
    }

    void showWidget() noexcept override {
        gtk_window_present(widget_.window);
        refresh(false);
    }

    void open() noexcept override {
        gtk_widget_set_visible(GTK_WIDGET(widget_.window), false);
        gtk_window_present(full_.window);
        refresh(false);
    }

    void quit() noexcept override {
        g_application_quit(G_APPLICATION(app_));
    }

private:
    GtkApplication* app_{};
    View full_, widget_;
    GtkWidget* status_{};
    std::unique_ptr<Tray> tray_;
    bool hasTray_{};
    std::optional<Report> usage_;
    std::optional<LiveReport> agents_;

    // Uses only GTK, which does not throw, so it is safe after any failure.
    void fail(const char* message) noexcept {
        for (auto* view : {&full_, &widget_}) {
            gtk_widget_set_visible(view->summary, true);
            gtk_label_set_text(GTK_LABEL(view->summary), message);
            gtk_widget_set_sensitive(view->refresh, true);
        }
    }

    void refresh(bool everything) noexcept {
        bool started = false;
        contain("start refresh", [&] { started = updates_.request(everything); }, [] {});
        if (!started) {
            fail("Unable to start reading local data. Try refreshing.");
            return;
        }
        // The shown numbers stay until new ones arrive.
        if (!everything && full_.shown) return;
        for (auto* view : {&full_, &widget_}) {
            gtk_widget_set_sensitive(view->refresh, false);
            gtk_label_set_text(GTK_LABEL(view->summary), "Reading local data…");
        }
    }

    void collect() noexcept {
        contain("display report", [this] {
            auto report = updates_.take();
            if (!report) return;
            usage_ = std::move(report);
            display();
            gtk_widget_set_sensitive(full_.refresh, true);
            gtk_widget_set_sensitive(widget_.refresh, true);
        }, [this] { fail("Unable to display usage. Try refreshing."); });
    }

    void collectAgents() noexcept {
        contain("display agents", [this] {
            auto agents = live_.take();
            if (!agents) return;
            agents_ = std::move(agents);
            display();
        }, [this] { fail("Unable to display running agents. Try refreshing."); });
    }

    // Live agents wait for the first numbers, so the lists are filled once.
    void display() {
        if (!usage_) return;
        const auto report = agents_ ? withAgents(*usage_, *agents_) : *usage_;
        full_.display(report, false);
        widget_.display(report, true);
    }

    void visibilityChanged() noexcept {
        contain("window changed", [this] {
            live_.show(gtk_widget_get_mapped(GTK_WIDGET(full_.window)) || gtk_widget_get_mapped(GTK_WIDGET(widget_.window)));
        }, [] {});
    }

    void create(View& view, bool compact) noexcept {
        view.window = GTK_WINDOW(gtk_application_window_new(app_));
        gtk_window_set_title(view.window, compact ? "Usage" : "Agent Usage Monitor");
        gtk_window_set_default_size(view.window, compact ? 430 : 730, compact ? 510 : 680);
        auto* header = GTK_HEADER_BAR(gtk_header_bar_new());
        gtk_window_set_titlebar(view.window, GTK_WIDGET(header));
        view.refresh = gtk_button_new_from_icon_name("view-refresh-symbolic");
        gtk_widget_set_tooltip_text(view.refresh, "Refresh");
        g_signal_connect_swapped(view.refresh, "clicked", G_CALLBACK(+[](Monitor* m) { m->refresh(true); }), this);
        gtk_header_bar_pack_start(header, view.refresh);

        auto* body = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
        margins(body, compact ? 10 : 18);
        gtk_window_set_child(view.window, body);
        if (!compact) {
            auto* title = label("Local agents");
            gtk_widget_add_css_class(title, "title-2");
            append(body, title);
        }
        view.summary = label("Reading local data…");
        gtk_widget_add_css_class(view.summary, "dim-label");
        append(body, view.summary);
        auto* scroll = gtk_scrolled_window_new();
        gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
        gtk_widget_set_vexpand(scroll, true);
        view.content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
        gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), view.content);
        append(body, scroll);

        if (!compact) {
            auto* info = gtk_expander_new("Sources and limits");
            auto* text = label(limits);
            margins(text, 8);
            gtk_expander_set_child(GTK_EXPANDER(info), text);
            append(body, info);
        }
        auto* actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        if (compact) {
            auto* button = gtk_button_new_with_label("Open window");
            g_signal_connect_swapped(button, "clicked", G_CALLBACK(+[](Monitor* m) { m->open(); }), this);
            append(actions, button);
        } else {
            status_ = label("Checking the system tray…");
            gtk_widget_set_hexpand(status_, true);
            append(actions, status_);
        }
        auto* exit = gtk_button_new_with_label("Exit");
        g_signal_connect_swapped(exit, "clicked", G_CALLBACK(+[](Monitor* m) { m->quit(); }), this);
        gtk_widget_set_halign(exit, GTK_ALIGN_END);
        gtk_widget_set_hexpand(exit, compact);
        append(actions, exit);
        append(body, actions);
        for (const auto* signal : {"map", "unmap"}) {
            g_signal_connect_after(view.window, signal, G_CALLBACK(+[](GtkWidget*, gpointer data) {
                static_cast<Monitor*>(data)->visibilityChanged();
            }), this);
        }
        g_signal_connect(view.window, "close-request", G_CALLBACK(+[](GtkWindow* window, gpointer data) -> gboolean {
            auto& self = *static_cast<Monitor*>(data);
            if (self.hasTray_ || window == self.widget_.window) {
                gtk_widget_set_visible(GTK_WIDGET(window), false);
            } else {
                self.quit();
            }
            return TRUE;
        }), this);
    }

    // Runs on a background thread. GLib calls back on the thread of the interface.
    template<auto Collect>
    void ready() noexcept {
        g_idle_add([](gpointer data) -> gboolean {
            (static_cast<Monitor*>(data)->*Collect)();
            return G_SOURCE_REMOVE;
        }, this);
    }

    // Last, so that their threads end before anything else.
    Updates updates_{[this] { ready<&Monitor::collect>(); }};
    LiveAgents live_{[this] { ready<&Monitor::collectAgents>(); }};
};
} // namespace

int main(int argc, char** argv) {
    int status = 1;
    contain("start", [&] {
        // The monitor is destroyed first because its windows belong to the application.
        const Object<GtkApplication> app(
            gtk_application_new("org.agentusagemonitor.desktop", static_cast<GApplicationFlags>(0)));
        Monitor monitor;
        g_signal_connect(app.get(), "activate", G_CALLBACK(+[](GtkApplication* self, gpointer data) {
            static_cast<Monitor*>(data)->activate(self);
        }), &monitor);
        status = g_application_run(G_APPLICATION(app.get()), argc, argv);
    }, [] {});
    return status;
}
