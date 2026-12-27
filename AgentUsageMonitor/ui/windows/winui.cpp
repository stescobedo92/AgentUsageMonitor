#include "winui.h"
#include "platform/error.h"
#include "platform/resource.h"
#include "tray.h"
#include "ui/live.h"
#include "ui/updates.h"
#include "resource.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <set>
#include <utility>

#include <commctrl.h>
#include <MddBootstrap.h>
#include <microsoft.ui.xaml.window.h>
// This macro would replace the animation method with the same name.
#undef GetCurrentTime

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.UI.Xaml.Interop.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.XamlTypeInfo.h>

namespace {
using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Automation;
using namespace Microsoft::UI::Xaml::Controls;
using namespace Microsoft::UI::Windowing;
using namespace aum;

using namespace std::chrono_literals;

// C++/WinRT failures do not derive from std::exception and hold a COM object. Convert them,
// so that one boundary handles every failure and nothing outlives the COM apartment.
template<typename Work>
void translated(const Work& work) {
    try {
        work();
    } catch (const hresult_error& failure) {
        throw std::system_error(static_cast<int32_t>(failure.code()), hresultCategory());
    }
}

HWND handle(const Window& window) {
    HWND hwnd{};
    check_hresult(window.as<IWindowNative>()->get_WindowHandle(&hwnd));
    return hwnd;
}

// Parse only trusted XAML embedded in the executable. Agent data is set via
// text properties and never interpreted as markup.
template<typename T>
T load(int id) {
    const auto module = GetModuleHandleW(nullptr);
    const auto resource = FindResourceW(module, MAKEINTRESOURCEW(id), RT_RCDATA);
    const auto bytes = static_cast<const char*>(LockResource(LoadResource(module, resource)));
    if (!bytes) {
        throw Error("An interface resource is missing");
    }
    auto markup = to_hstring(std::string_view(bytes, SizeofResource(module, resource)));
    return Markup::XamlReader::Load(markup).as<T>();
}

template<typename T>
T child(const FrameworkElement& parent, const wchar_t* name) {
    auto value = parent.FindName(name).try_as<T>();
    if (!value) {
        throw Error("An interface element is missing");
    }
    return value;
}

struct View {
    Window window{nullptr};
    Grid root{nullptr};
    TextBlock summary{nullptr};
    StackPanel body{nullptr};
    StackPanel cards{nullptr};
    StackPanel live{nullptr};
    TextBlock liveSummary{nullptr};
    Button refresh{nullptr};
    ResourceDictionary agentIcons{nullptr};
    bool compact{};
    std::vector<Section> shown;
    std::vector<LiveRow> agents;

    void create(bool panel) {
        compact = panel;
        window = Window();
        window.Title(panel ? L"Local usage" : L"Agent Usage Monitor");
        root = load<Grid>(panel ? IDR_PANEL : IDR_MAIN);
        agentIcons = load<ResourceDictionary>(IDR_AGENT_ICONS);
        window.SystemBackdrop(Media::MicaBackdrop{});
        window.Content(root);
        summary = child<TextBlock>(root, L"Summary");
        body = child<StackPanel>(root, L"Body");
        cards = child<StackPanel>(root, L"Cards");
        live = child<StackPanel>(root, L"Live");
        liveSummary = child<TextBlock>(root, L"LiveSummary");
        refresh = child<Button>(root, L"Refresh");
        auto appWindow = window.AppWindow();
        const auto hwnd = handle(window);
        auto presenter = appWindow.Presenter().as<OverlappedPresenter>();
        if (AppWindowTitleBar::IsCustomizationSupported()) {
            appWindow.TitleBar().PreferredTheme(TitleBarTheme::UseDefaultAppMode);
        }
        if (panel) {
            presenter.SetBorderAndTitleBar(true, false);
            presenter.IsResizable(false);
            presenter.IsMaximizable(false);
            presenter.IsMinimizable(false);
            presenter.IsAlwaysOnTop(true);
            appWindow.IsShownInSwitchers(false);
        }
        const auto width = scaled(panel ? 430 : 880, hwnd);
        const auto height = scaled(panel ? 340 : 810, hwnd);
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        appWindow.Resize({std::min<int>(width, work.right - work.left),
                          std::min<int>(height, work.bottom - work.top)});
    }

    // Each card owns its visual. Unknown agents retain the XAML fallback.
    void setIcon(const FrameworkElement& card, const std::string& agent) const {
        const auto key = box_value(to_hstring(agent));
        if (agentIcons.HasKey(key)) {
            const auto icon = agentIcons.Lookup(key).as<DataTemplate>().LoadContent();
            child<Viewbox>(card, L"AgentIcon").Child(icon.as<UIElement>());
        }
    }

    void populate(const FrameworkElement& card, const Section& data) const {
        auto title = child<TextBlock>(card, L"Name");
        title.Text(to_hstring(data.name));
        auto source = child<TextBlock>(card, L"Source");
        auto values = child<Grid>(card, L"Metrics");
        setIcon(card, data.name);
        const bool missing = data.rows.empty() || data.rows.front().unit.empty();
        const auto note = missing ? "Unavailable" : data.note();
        child<Border>(card, L"Badge").Visibility(note.empty() ? Visibility::Collapsed : Visibility::Visible);
        child<TextBlock>(card, L"Note").Text(to_hstring(note));
        if (compact) {
            AutomationProperties::SetName(card, to_hstring(data.name + (note.empty() ? "" : ", " + note)));
        }
        values.Children().Clear();
        values.RowDefinitions().Clear();
        values.ColumnDefinitions().Clear();
        if (missing) {
            values.Visibility(Visibility::Collapsed);
            if (!compact) {
                auto grid = card.as<Grid>();
                grid.Padding({14, 10, 14, 10});
                grid.RowSpacing(0);
                title.FontSize(15);
            }
            source.Text(data.rows.empty() ? L"No measurements" : to_hstring(data.rows.front().metric));
        } else {
            values.Visibility(Visibility::Visible);
            source.Text(to_hstring(data.source));
            const int columns = compact ? 2 : data.rows.size() > 6 ? 4 : 3;
            for (int i = 0; i < columns; ++i) {
                values.ColumnDefinitions().Append(ColumnDefinition{});
            }
            int index = 0;
            for (const auto& row : data.rows) {
                auto field = load<StackPanel>(IDR_NUMBER);
                const auto label = child<TextBlock>(field, L"Label");
                label.Text(to_hstring(row.metric));
                auto number = child<TextBlock>(field, L"Number");
                Documents::Run amount, unit;
                amount.Text(to_hstring(row.amount));
                unit.Text(to_hstring("  " + row.unit));
                unit.FontSize(12);
                unit.FontWeight(label.FontWeight());
                unit.Foreground(label.Foreground());
                number.Inlines().Append(amount);
                number.Inlines().Append(unit);
                if (compact) {
                    number.FontSize(19);
                }
                if (index % columns == 0) {
                    values.RowDefinitions().Append(RowDefinition{});
                }
                Grid::SetRow(field, index / columns);
                Grid::SetColumn(field, index % columns);
                if (data.rows.size() == 1) {
                    Grid::SetColumnSpan(field, columns);
                }
                values.Children().Append(field);
                ++index;
            }
        }
    }

    // Changes only the texts that differ, for a card that shows the same rows.
    static void update(const FrameworkElement& card, const Section& data, const Section& old) {
        const auto fields = child<Grid>(card, L"Metrics").Children();
        for (uint32_t i = 0; i < fields.Size(); ++i) {
            const auto& row = data.rows[i];
            if (row == old.rows[i]) continue;
            const auto texts = child<TextBlock>(fields.GetAt(i).as<FrameworkElement>(), L"Number").Inlines();
            texts.GetAt(0).as<Documents::Run>().Text(to_hstring(row.amount));
            texts.GetAt(1).as<Documents::Run>().Text(to_hstring("  " + row.unit));
        }
    }

    void render(const Report& report) {
        summary.Text(to_hstring(compact && !report.sections.empty()
            ? "Updated at " + report.updated : report.summary));
        refresh.IsEnabled(true);
        auto children = cards.Children();
        // Retain the actual controls (and keyboard focus) across normal refreshes.
        bool reuse = children.Size() == report.sections.size() && shown.size() == report.sections.size();
        std::set<hstring> expanded;
        if (compact) {
            for (uint32_t i = 0; i < children.Size(); ++i) {
                auto toggle = children.GetAt(i).as<Expander>();
                if (toggle.IsExpanded()) {
                    expanded.insert(AutomationProperties::GetAutomationId(toggle));
                }
            }
        }
        for (auto i = 0uz; reuse && i < report.sections.size(); ++i) {
            // Only a compact card can switch between numbers and a reason.
            reuse = compact ? shown[i].name == report.sections[i].name : sameLayout(shown[i], report.sections[i]);
        }
        // After a failure below, the next report builds every card again.
        const auto old = std::exchange(shown, {});
        if (!reuse) children.Clear();
        uint32_t index = 0;
        for (const auto& section : report.sections) {
            if (reuse) {
                const auto card = children.GetAt(index).as<FrameworkElement>();
                const auto& before = old[index++];
                if (sameLayout(before, section)) {
                    update(card, section, before);
                } else {
                    populate(card, section);
                }
            } else if (compact) {
                auto toggle = load<Expander>(IDR_EXPANDER);
                const auto id = to_hstring(section.name);
                AutomationProperties::SetAutomationId(toggle, id);
                populate(toggle, section);
                toggle.IsExpanded(expanded.contains(id));
                children.Append(toggle);
            } else {
                auto card = load<Grid>(IDR_SECTION);
                populate(card, section);
                children.Append(card);
            }
        }
        shown = report.sections;
    }

    void render(const LiveReport& report) {
        auto text = report.summary;
        for (const auto& notice : report.notices) text += "  ·  " + notice;
        liveSummary.Text(to_hstring(text));
        // The panel gives an overview. The window lists the rest.
        const auto count = std::min<std::size_t>(report.rows.size(), compact ? 4 : report.rows.size());
        const auto children = live.Children();
        const bool reuse = children.Size() == count && agents.size() == report.rows.size() &&
            std::ranges::equal(agents, report.rows, [](const LiveRow& a, const LiveRow& b) {
                return a.name == b.name && a.detail == b.detail && a.badge == b.badge;
            });
        // After a failure below, the next report builds every row again.
        const auto old = std::exchange(agents, {});
        if (!reuse) children.Clear();
        for (auto i = 0uz; i < count; ++i) {
            const auto& row = report.rows[i];
            if (reuse && old[i] == row) continue;
            const auto card = reuse ? children.GetAt(static_cast<uint32_t>(i)).as<Grid>() : load<Grid>(IDR_AGENT);
            const auto detail = (row.uptime.empty() ? "Start time unavailable" : "Running for " + row.uptime) + "  ·  " + row.detail;
            child<TextBlock>(card, L"Detail").Text(to_hstring(detail));
            AutomationProperties::SetName(card, to_hstring(row.name + ", " + row.badge + ", " + detail));
            if (reuse) continue;
            child<TextBlock>(card, L"Name").Text(to_hstring(row.name));
            child<TextBlock>(card, L"Note").Text(to_hstring(row.badge));
            setIcon(card, row.agent);
            children.Append(card);
        }
        agents = report.rows;
    }
};

struct App : ApplicationT<App, Markup::IXamlMetadataProvider> {
    explicit App(bool& started) : initialized(started) {}
    bool& initialized;
    XamlTypeInfo::XamlControlsXamlMetaDataProvider types;
    Markup::IXamlType GetXamlType(Windows::UI::Xaml::Interop::TypeName const& name) {
        return types.GetXamlType(name);
    }
    Markup::IXamlType GetXamlType(hstring const& name) { return types.GetXamlType(name); }
    com_array<Markup::XmlnsDefinition> GetXmlnsDefinitions() { return types.GetXmlnsDefinitions(); }
    View full, panel;
    Tray tray;
    Microsoft::UI::Dispatching::DispatcherQueueTimer dismissPanel{nullptr};
    Microsoft::UI::Dispatching::DispatcherQueue queue{nullptr};
    // Last, so that its thread ends before anything else.
    Updates updates{[this] {
        contain("report ready", [this] { queue.TryEnqueue([this] { display(); }); }, [] {});
    }};
    LiveAgents live{[this] {
        contain("agents ready", [this] { queue.TryEnqueue([this] { displayAgents(); }); }, [] {});
    }};

    // Every event handler runs through here. A failure shows a message instead of ending the app.
    template<typename Work>
    void react(const char* where, const Work& work) noexcept {
        contain(where, [&] { translated(work); }, [this] { translated([this] { reportError(); }); });
    }

    void reportError() {
        for (auto* view : {&full, &panel}) {
            view->refresh.IsEnabled(true);
            view->summary.Text(L"Unable to display usage. Try refreshing.");
        }
    }

    void display() noexcept {
        react("display report", [this] {
            if (const auto report = updates.take()) {
                full.render(*report);
                panel.render(*report);
            }
        });
    }

    void displayAgents() noexcept {
        react("display agents", [this] {
            if (const auto report = live.take()) {
                full.render(*report);
                panel.render(*report);
            }
        });
    }

    void watch(const View& view) {
        view.window.AppWindow().Changed([this](auto&&, auto&&) {
            react("window changed", [this] {
                live.show(std::ranges::any_of(std::array{&full, &panel}, [](const View* each) {
                    const auto hwnd = handle(each->window);
                    return IsWindowVisible(hwnd) && !IsIconic(hwnd);
                }));
            });
        });
    }

    void update(bool everything) {
        if (!updates.request(everything)) {
            reportError();
            return;
        }
        // The shown numbers stay until new ones arrive.
        if (!everything && !full.shown.empty()) return;
        for (auto* view : {&full, &panel}) {
            view->refresh.IsEnabled(false);
            view->summary.Text(L"Reading local data…");
        }
    }

    void open() {
        panel.window.AppWindow().Hide();
        full.window.Activate();
        if (IsIconic(handle(full.window))) {
            ShowWindow(handle(full.window), SW_RESTORE);
        }
        SetForegroundWindow(handle(full.window));
        update(false);
    }

    void showPanel() {
        dismissPanel.Stop();
        panel.window.Activate();
        tray.showWidget(handle(panel.window));
        fitPanel();
        update(false);
    }

    void fitPanel() {
        const auto hwnd = handle(panel.window);
        if (!IsWindowVisible(hwnd) || panel.root.ActualHeight() <= 0) return;
        const auto viewport = child<ScrollViewer>(panel.root, L"Viewport");
        const double chrome = panel.root.ActualHeight() - viewport.ActualHeight();
        const auto height = std::max(174.0, chrome + panel.body.ActualHeight() + 10.0);
        tray.showWidget(hwnd, static_cast<int>(std::ceil(height * GetDpiForWindow(hwnd) / 96.0)));
    }

    void quit() {
        dismissPanel.Stop();
        tray.detach();
        RemoveWindowSubclass(handle(full.window), messages, 1);
        // The framework does not promise to destroy this object before the process ends.
        updates.stop();
        live.stop();
        Exit();
    }

    void attach() {
        tray.attach(handle(full.window));
        child<TextBlock>(full.root, L"TrayStatus").Text(tray.available()
            ? L"Closing this window keeps the monitor in the notification area."
            : L"System tray unavailable. Closing the window exits the app.");
        if (!tray.available()) {
            open();
        }
    }

    static LRESULT CALLBACK messages(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR user) noexcept {
        auto& self = *reinterpret_cast<App*>(user);
        if (message == Tray::notification) {
            self.react("notification icon", [&] {
                switch (self.tray.handle(w, l)) {
                case Action::widget: self.showPanel(); break;
                case Action::open: self.open(); break;
                case Action::quit: self.quit(); break;
                case Action::none: break;
                }
            });
            return 0;
        }
        if (message == self.tray.recreated && self.tray.recreated) {
            self.react("notification area", [&] { self.attach(); });
            return 0;
        }
        const auto result = DefSubclassProc(window, message, w, l);
        if (message == WM_GETMINMAXINFO) {
            reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {scaled(660, window), scaled(440, window)};
        }
        return result;
    }

    void OnLaunched(LaunchActivatedEventArgs const&) {
        contain("launch", [this] {
            translated([this] { launch(); });
            initialized = true;
        }, [this] {
            tray.detach();
            Exit();
        });
    }

    void launch() {
        Resources().MergedDictionaries().Append(XamlControlsResources{});
        full.create(false);
        panel.create(true);
        panel.body.SizeChanged([this](auto&&, auto&&) { react("panel size", [this] { fitPanel(); }); });
        queue = full.window.DispatcherQueue();
        watch(full);
        watch(panel);
        for (auto* view : {&full, &panel}) {
            view->refresh.Click([this](auto&&, auto&&) { react("refresh", [this] { update(true); }); });
            child<Button>(view->root, L"Exit").Click([this](auto&&, auto&&) { react("exit", [this] { quit(); }); });
        }
        child<Button>(panel.root, L"Open").Click([this](auto&&, auto&&) { react("open", [this] { open(); }); });
        child<Button>(panel.root, L"Close").Click([this](auto&&, auto&&) {
            react("close panel", [this] { panel.window.AppWindow().Hide(); });
        });
        child<Button>(full.root, L"Limits").Click([this](auto&&, auto&&) {
            react("limits", [this] {
                ContentDialog dialog;
                dialog.XamlRoot(full.root.XamlRoot());
                dialog.Title(box_value(L"Sources and limits"));
                dialog.Content(box_value(to_hstring(limits)));
                dialog.CloseButtonText(L"OK");
                dialog.ShowAsync();
            });
        });
        full.window.AppWindow().Closing([this](auto&& sender, auto&& event) {
            react("close window", [&] {
                event.Cancel(true);
                if (tray.available()) {
                    sender.Hide();
                } else {
                    quit();
                }
            });
        });
        panel.window.AppWindow().Closing([this](auto&& sender, auto&& event) {
            react("close panel", [&] {
                event.Cancel(true);
                sender.Hide();
            });
        });
        // A keyboard or accessibility focus transfer can briefly deactivate
        // the top-level window while focus moves to its XAML content.
        dismissPanel = panel.window.DispatcherQueue().CreateTimer();
        dismissPanel.Interval(120ms);
        dismissPanel.IsRepeating(false);
        dismissPanel.Tick([this](auto&&, auto&&) {
            react("dismiss panel", [this] {
                const auto hwnd = handle(panel.window);
                if (IsWindowVisible(hwnd) && GetAncestor(GetForegroundWindow(), GA_ROOT) != hwnd) {
                    panel.window.AppWindow().Hide();
                }
            });
        });
        panel.window.Activated([this](auto&&, WindowActivatedEventArgs const& event) {
            react("activate panel", [&] {
                if (event.WindowActivationState() == WindowActivationState::Deactivated) {
                    dismissPanel.Start();
                } else {
                    dismissPanel.Stop();
                }
            });
        });
        if (SetWindowSubclass(handle(full.window), messages, 1, reinterpret_cast<DWORD_PTR>(this))) {
            attach();
        } else {
            child<TextBlock>(full.root, L"TrayStatus").Text(L"System tray unavailable. Closing the window exits the app.");
            open();
        }
    }
};
} // namespace

bool runWinUI() {
    // The 2.x framework is identified by its major version.
    PACKAGE_VERSION minimum{};
    minimum.Major = 2;
    minimum.Minor = 7;
    minimum.Build = 2;
    if (FAILED(MddBootstrapInitialize(0x00020000, nullptr, minimum))) {
        return false;
    }
    const ScopeExit shutdown([] { MddBootstrapShutdown(); });
    bool initialized = false;
    contain("WinUI", [&] {
        translated([] { init_apartment(apartment_type::single_threaded); });
        const ScopeExit leave([] { uninit_apartment(); });
        translated([&] {
            Application::Start([&initialized](auto&&) { make<App>(initialized); });
        });
    }, [&] { initialized = false; });
    return initialized;
}
