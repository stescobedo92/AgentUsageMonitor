#include "winui.h"
#include "tray.h"
#include "ui/report.h"
#include "resource.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <set>

#include <commctrl.h>
#include <MddBootstrap.h>
#include <microsoft.ui.xaml.window.h>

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
        throw hresult_error(E_FAIL);
    }
    auto markup = to_hstring(std::string_view(bytes, SizeofResource(module, resource)));
    return Markup::XamlReader::Load(markup).as<T>();
}

template<typename T>
T child(const FrameworkElement& parent, const wchar_t* name) {
    auto value = parent.FindName(name).try_as<T>();
    if (!value) {
        throw hresult_error(E_UNEXPECTED);
    }
    return value;
}

struct View {
    Window window{nullptr};
    Grid root{nullptr};
    TextBlock summary{nullptr};
    StackPanel cards{nullptr};
    Button refresh{nullptr};
    ResourceDictionary agentIcons{nullptr};
    bool compact{};

    void create(bool panel) {
        compact = panel;
        window = Window();
        window.Title(panel ? L"Local usage" : L"Agent Usage Monitor");
        root = load<Grid>(panel ? IDR_PANEL : IDR_MAIN);
        agentIcons = load<ResourceDictionary>(IDR_AGENT_ICONS);
        window.SystemBackdrop(Media::MicaBackdrop{});
        window.Content(root);
        summary = child<TextBlock>(root, L"Summary");
        cards = child<StackPanel>(root, L"Cards");
        refresh = child<Button>(root, L"Refresh");
        auto appWindow = window.AppWindow();
        const auto dpi = GetDpiForWindow(handle(window));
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
        const auto width = MulDiv(panel ? 430 : 880, dpi, 96);
        const auto height = MulDiv(panel ? 340 : 810, dpi, 96);
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        appWindow.Resize({std::min<int>(width, work.right - work.left),
                          std::min<int>(height, work.bottom - work.top)});
    }

    void populate(const FrameworkElement& card, const Section& data) const {
        auto title = child<TextBlock>(card, L"Name");
        title.Text(to_hstring(data.name));
        auto source = child<TextBlock>(card, L"Source");
        auto values = child<Grid>(card, L"Metrics");
        // Each card owns its visual. Unknown agents retain the XAML fallback.
        const auto key = box_value(to_hstring(data.name));
        if (agentIcons.HasKey(key)) {
            const auto icon = agentIcons.Lookup(key).as<DataTemplate>().LoadContent();
            child<Viewbox>(card, L"AgentIcon").Child(icon.as<UIElement>());
        }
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

    void render(const Report& report) const {
        summary.Text(to_hstring(compact && !report.sections.empty()
            ? "Updated at " + report.updated : report.summary));
        auto children = cards.Children();
        // Retain the actual controls (and keyboard focus) across normal refreshes.
        bool reuse = compact && children.Size() == report.sections.size();
        std::set<hstring> expanded;
        if (compact) {
            for (uint32_t i = 0; i < children.Size(); ++i) {
                auto toggle = children.GetAt(i).as<Expander>();
                auto id = AutomationProperties::GetAutomationId(toggle);
                reuse = reuse && id == to_hstring(report.sections[i].name);
                if (toggle.IsExpanded()) {
                    expanded.insert(id);
                }
            }
        }
        if (!reuse) children.Clear();
        uint32_t index = 0;
        for (const auto& section : report.sections) {
            if (reuse) {
                populate(children.GetAt(index++).as<Expander>(), section);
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
        refresh.IsEnabled(true);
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
    Refresh scan;
    Microsoft::UI::Dispatching::DispatcherQueueTimer timer{nullptr};
    Microsoft::UI::Dispatching::DispatcherQueueTimer dismissPanel{nullptr};

    void reportError() {
        for (auto* view : {&full, &panel}) {
            view->refresh.IsEnabled(true);
            view->summary.Text(L"Unable to display usage. Try refreshing.");
        }
    }

    void update() {
        if (timer.IsRunning()) {
            return;
        }
        if (!scan.start()) {
            reportError();
            return;
        }
        for (auto* view : {&full, &panel}) {
            view->refresh.IsEnabled(false);
            view->summary.Text(L"Reading local data…");
        }
        timer.Start();
    }

    void open() {
        panel.window.AppWindow().Hide();
        full.window.Activate();
        if (IsIconic(handle(full.window))) {
            ShowWindow(handle(full.window), SW_RESTORE);
        }
        SetForegroundWindow(handle(full.window));
        update();
    }

    void showPanel() {
        dismissPanel.Stop();
        panel.window.Activate();
        tray.showWidget(handle(panel.window));
        fitPanel();
        update();
    }

    void fitPanel() {
        const auto hwnd = handle(panel.window);
        if (!IsWindowVisible(hwnd) || panel.root.ActualHeight() <= 0) return;
        const auto viewport = child<ScrollViewer>(panel.root, L"Viewport");
        const double chrome = panel.root.ActualHeight() - viewport.ActualHeight();
        const auto height = std::max(174.0, chrome + panel.cards.ActualHeight() + 10.0);
        tray.showWidget(hwnd, static_cast<int>(std::ceil(height * GetDpiForWindow(hwnd) / 96.0)));
    }

    void quit() {
        timer.Stop();
        dismissPanel.Stop();
        tray.detach();
        RemoveWindowSubclass(handle(full.window), messages, 1);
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
        try {
            if (message == Tray::notification) {
                switch (self.tray.handle(w, l)) {
                case Action::widget: self.showPanel(); break;
                case Action::open: self.open(); break;
                case Action::quit: self.quit(); break;
                case Action::none: break;
                }
                return 0;
            }
            if (message == self.tray.recreated && self.tray.recreated) {
                self.attach();
                return 0;
            }
            if (message == WM_GETMINMAXINFO) {
                const auto result = DefSubclassProc(window, message, w, l);
                const auto dpi = GetDpiForWindow(window);
                reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {MulDiv(660, dpi, 96), MulDiv(440, dpi, 96)};
                return result;
            }
        } catch (const hresult_error&) {
            self.reportError();
        }
        return DefSubclassProc(window, message, w, l);
    }

    void OnLaunched(LaunchActivatedEventArgs const&) {
        try {
            launch();
            initialized = true;
        } catch (const hresult_error&) {
            tray.detach();
            Exit();
        }
    }

    void launch() {
        Resources().MergedDictionaries().Append(XamlControlsResources{});
        full.create(false);
        panel.create(true);
        panel.cards.SizeChanged([this](auto&&, auto&&) { fitPanel(); });
        timer = full.window.DispatcherQueue().CreateTimer();
        timer.Interval(60ms);
        timer.Tick([this](auto&&, auto&&) {
            if (auto snapshot = scan.poll()) {
                timer.Stop();
                try {
                    full.render(*snapshot);
                    panel.render(*snapshot);
                } catch (const hresult_error&) {
                    reportError();
                }
            }
        });
        for (auto* view : {&full, &panel}) {
            view->refresh.Click([this](auto&&, auto&&) { update(); });
            child<Button>(view->root, L"Exit").Click([this](auto&&, auto&&) { quit(); });
        }
        child<Button>(panel.root, L"Open").Click([this](auto&&, auto&&) { open(); });
        child<Button>(panel.root, L"Close").Click([this](auto&&, auto&&) { panel.window.AppWindow().Hide(); });
        child<Button>(full.root, L"Limits").Click([this](auto&&, auto&&) {
            ContentDialog dialog;
            dialog.XamlRoot(full.root.XamlRoot());
            dialog.Title(box_value(L"Sources and limits"));
            dialog.Content(box_value(to_hstring(limits)));
            dialog.CloseButtonText(L"OK");
            dialog.ShowAsync();
        });
        full.window.AppWindow().Closing([this](auto&& sender, auto&& event) {
            event.Cancel(true);
            if (tray.available()) {
                sender.Hide();
            } else {
                quit();
            }
        });
        panel.window.AppWindow().Closing([](auto&& sender, auto&& event) {
            event.Cancel(true);
            sender.Hide();
        });
        // A keyboard or accessibility focus transfer can briefly deactivate
        // the top-level window while focus moves to its XAML content.
        dismissPanel = panel.window.DispatcherQueue().CreateTimer();
        dismissPanel.Interval(120ms);
        dismissPanel.IsRepeating(false);
        dismissPanel.Tick([this](auto&&, auto&&) {
            const auto hwnd = handle(panel.window);
            if (IsWindowVisible(hwnd) && GetAncestor(GetForegroundWindow(), GA_ROOT) != hwnd) {
                panel.window.AppWindow().Hide();
            }
        });
        panel.window.Activated([this](auto&&, WindowActivatedEventArgs const& event) {
            if (event.WindowActivationState() == WindowActivationState::Deactivated) {
                dismissPanel.Start();
            } else {
                dismissPanel.Stop();
            }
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
    bool initialized = false;
    try {
        init_apartment(apartment_type::single_threaded);
        try {
            Application::Start([&initialized](auto&&) { make<App>(initialized); });
        } catch (const hresult_error&) {
            initialized = false;
        }
        uninit_apartment();
    } catch (const hresult_error&) {
        initialized = false;
    }
    MddBootstrapShutdown();
    return initialized;
}
