#include "list.h"
#include "platform/error.h"
#include "resource.h"
#include "tray.h"
#include "ui/live.h"
#include "ui/updates.h"
#ifdef AUM_WINUI
#include "winui.h"
#endif

#include <commctrl.h>

#include <utility>

namespace {
using namespace aum;
constexpr UINT rescale = WM_APP + 2;
constexpr UINT reportReady = WM_APP + 3;
constexpr UINT agentsReady = WM_APP + 4;
constexpr UINT visibilityChanged = WM_APP + 5;

class Monitor {
public:
    int run(HINSTANCE instance) {
        if (!CreateDialogParamW(instance, MAKEINTRESOURCEW(IDD_MONITOR), nullptr, procedure,
                                reinterpret_cast<LPARAM>(this))) {
            return 1;
        }
        MSG message{};
        int status = 0;
        while ((status = GetMessageW(&message, nullptr, 0, 0)) > 0) {
            if ((widget_ && IsDialogMessageW(widget_, &message)) || IsDialogMessageW(window_, &message)) {
                continue;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        return status < 0 || failed_ ? 1 : 0;
    }

    static INT_PTR CALLBACK procedure(HWND window, UINT message, WPARAM w, LPARAM l) noexcept {
        auto* self = reinterpret_cast<Monitor*>(GetWindowLongPtrW(window, DWLP_USER));
        if (message == WM_INITDIALOG) {
            self = reinterpret_cast<Monitor*>(l);
            SetWindowLongPtrW(window, DWLP_USER, l);
            self->window_ = window;
        }
        if (!self) {
            return FALSE;
        }
        INT_PTR result = TRUE;
        contain("window message", [&] { result = self->handle(message, w, l); }, [&] {
            self->failed_ = true;
            DestroyWindow(window);
        });
        return result;
    }

private:
    HWND window_{};
    HWND list_{};
    HWND widget_{};
    bool failed_ = false;
    Font titleFont_;
    Tray tray_;
    std::optional<Report> shown_;
    std::optional<Report> usage_;
    std::optional<LiveReport> agents_;
    // Last, so that their threads end before anything else.
    Updates updates_{[this] { PostMessageW(window_, reportReady, 0, 0); }};
    LiveAgents live_{[this] { PostMessageW(window_, agentsReady, 0, 0); }};

    void layout() const {
        RECT client{};
        GetClientRect(window_, &client);
        RECT units{0, 0, 4, 8};
        MapDialogRect(window_, &units);
        const auto x = [&](int value) { return MulDiv(value, units.right, 4); };
        const auto y = [&](int value) { return MulDiv(value, units.bottom, 8); };
        const auto move = [&](int id, int left, int top, int width, int height) {
            MoveWindow(GetDlgItem(window_, id), left, top, width, height, TRUE);
        };
        const int width = client.right;
        const int height = client.bottom;
        move(IDC_TITLE, x(12), y(8), width - x(207), y(22));
        move(IDC_LIMITS, width - x(184), y(11), x(92), y(18));
        move(IDC_REFRESH, width - x(86), y(11), x(74), y(18));
        move(IDC_SUMMARY, x(12), y(33), width - x(24), y(14));
        move(IDC_REPORT, x(12), y(50), width - x(24), height - y(83));
        move(IDC_TRAY, x(12), height - y(22), width - x(96), y(17));
        move(IDC_EXIT, width - x(74), height - y(26), x(62), y(18));
        sizeColumns(list_);
    }

    void scaleTitle() {
        LOGFONTW font{};
        const auto system = reinterpret_cast<HFONT>(SendMessageW(window_, WM_GETFONT, 0, 0));
        if (!GetObjectW(system, sizeof(font), &font)) {
            return;
        }
        font.lfHeight = MulDiv(font.lfHeight, 16, 9);
        font.lfWeight = FW_SEMIBOLD;
        if (Font next(CreateFontIndirectW(&font)); next) {
            const auto handle = reinterpret_cast<WPARAM>(next.get());
            SendDlgItemMessageW(window_, IDC_TITLE, WM_SETFONT, handle, TRUE);
            if (widget_) {
                SendDlgItemMessageW(widget_, IDC_TITLE, WM_SETFONT, handle, TRUE);
            }
            // Release the old font only after both windows use the new one.
            titleFont_ = std::move(next);
        }
    }

    // Calls only C functions, so nothing here throws.
    static INT_PTR CALLBACK widgetProcedure(HWND widget, UINT message, WPARAM w, LPARAM l) noexcept {
        if (message == WM_INITDIALOG) {
            SetWindowLongPtrW(widget, DWLP_USER, l);
            setupList(GetDlgItem(widget, IDC_REPORT));
            return TRUE;
        }
        HWND owner = reinterpret_cast<HWND>(GetWindowLongPtrW(widget, DWLP_USER));
        if (!owner) {
            return FALSE;
        }
        if ((message == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE) || message == WM_CLOSE ||
            (message == WM_COMMAND && LOWORD(w) == IDCANCEL)) {
            ShowWindow(widget, SW_HIDE);
            return TRUE;
        }
        if (message == WM_COMMAND) {
            PostMessageW(owner, WM_COMMAND, w, l);
            return TRUE;
        }
        if (message == WM_SIZE) {
            sizeColumns(GetDlgItem(widget, IDC_REPORT));
        }
        if (message == WM_WINDOWPOSCHANGED) PostMessageW(owner, visibilityChanged, 0, 0);
        return FALSE;
    }

    // Live agents wait for the first numbers, so the lists are filled once.
    void display() {
        if (usage_) display(agents_ ? withAgents(*usage_, *agents_) : *usage_);
    }

    void display(Report report) {
        // Empty after a failure, so the next report fills the lists again.
        const auto before = std::exchange(shown_, std::nullopt);
        const auto* heading = report.sections.empty() ? L"No local data" : L"Local agents";
        // Keeps the scroll position, the focus and the expanded groups.
        if (before && sameLayout(*before, report)) {
            updateList(list_, report, *before);
            if (widget_) updateList(GetDlgItem(widget_, IDC_REPORT), report, *before);
            SetDlgItemTextW(window_, IDC_SUMMARY, wide(report.summary).c_str());
            if (widget_) SetDlgItemTextW(widget_, IDC_TITLE, heading);
            shown_ = std::move(report);
            return;
        }
        const auto ok = displayList(list_, report, false);
        bool complete = ok;
        SetDlgItemTextW(window_, IDC_SUMMARY, ok ? wide(report.summary).c_str() : L"Unable to display metrics.");
        if (widget_) {
            const auto shown = displayList(GetDlgItem(widget_, IDC_REPORT), report, true);
            SetDlgItemTextW(widget_, IDC_TITLE, shown ? heading : L"Unable to display data");
            complete = complete && shown;
        }
        if (complete) shown_ = std::move(report);
    }

    void enableRefresh(bool enabled) const {
        EnableWindow(GetDlgItem(window_, IDC_REFRESH), enabled);
        if (widget_) {
            EnableWindow(GetDlgItem(widget_, IDC_REFRESH), enabled);
        }
    }

    void refresh(bool everything) {
        if (!updates_.request(everything)) {
            SetDlgItemTextW(window_, IDC_SUMMARY, L"Unable to start reading local data.");
            return;
        }
        // The shown numbers stay until new ones arrive.
        if (!everything && shown_) return;
        SetDlgItemTextW(window_, IDC_SUMMARY, L"Reading local data…");
        if (widget_) {
            SetDlgItemTextW(widget_, IDC_TITLE, L"Refreshing…");
        }
        enableRefresh(false);
    }

    void attachTray() {
        tray_.attach(window_);
        SetDlgItemTextW(window_, IDC_TRAY, tray_.available()
            ? L"Closing this window keeps the monitor in the notification area."
            : L"System tray unavailable. Closing the window exits the app.");
    }

    void open() {
        if (widget_) {
            ShowWindow(widget_, SW_HIDE);
        }
        if (IsIconic(window_)) {
            ShowWindow(window_, SW_RESTORE);
        }
        SetWindowPos(window_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        SetForegroundWindow(window_);
        refresh(false);
    }

    INT_PTR handle(UINT message, WPARAM w, LPARAM l) {
        if (tray_.recreated && message == tray_.recreated) {
            attachTray();
            if (!tray_.available()) {
                open();
            }
            return TRUE;
        }
        switch (message) {
        case WM_INITDIALOG:
#ifdef AUM_WINUI
            SetWindowTextW(window_, L"Agent Usage Monitor · Win32 (WinUI 3 unavailable)");
#endif
            list_ = GetDlgItem(window_, IDC_REPORT);
            setupList(list_);
            scaleTitle();
            layout();
            attachTray();
            widget_ = CreateDialogParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_WIDGET),
                                         window_, widgetProcedure, reinterpret_cast<LPARAM>(window_));
            if (widget_) {
                SendDlgItemMessageW(widget_, IDC_TITLE, WM_SETFONT, reinterpret_cast<WPARAM>(titleFont_.get()), TRUE);
            }
            if (!tray_.available()) {
                PostMessageW(window_, WM_COMMAND, IDC_OPEN, 0);
            }
            return TRUE;
        case WM_SIZE:
            if (w != SIZE_MINIMIZED && list_) {
                layout();
            }
            return TRUE;
        case WM_DPICHANGED:
            PostMessageW(window_, rescale, 0, 0);
            return FALSE; // Let the per-monitor-aware dialog manager scale first.
        case rescale:
            scaleTitle();
            layout();
            return TRUE;
        case WM_GETMINMAXINFO: {
            RECT minimum{0, 0, 410, 230};
            MapDialogRect(window_, &minimum);
            AdjustWindowRectExForDpi(&minimum, static_cast<DWORD>(GetWindowLongPtrW(window_, GWL_STYLE)),
                                     FALSE, 0, GetDpiForWindow(window_));
            reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize =
                {minimum.right - minimum.left, minimum.bottom - minimum.top};
            return TRUE;
        }
        case reportReady:
            enableRefresh(true);
            if (auto report = updates_.take()) {
                usage_ = std::move(report);
                display();
            }
            return TRUE;
        case agentsReady:
            if (auto agents = live_.take()) {
                agents_ = std::move(agents);
                display();
            }
            return TRUE;
        case WM_WINDOWPOSCHANGED:
            PostMessageW(window_, visibilityChanged, 0, 0);
            return FALSE;
        case visibilityChanged:
            live_.show((IsWindowVisible(window_) && !IsIconic(window_)) || (widget_ && IsWindowVisible(widget_)));
            return TRUE;
        case Tray::notification:
            switch (tray_.handle(w, l)) {
            case Action::widget:
                if (widget_) {
                    tray_.showWidget(widget_);
                    refresh(false);
                } else {
                    open();
                }
                break;
            case Action::open: open(); break;
            case Action::quit: DestroyWindow(window_); break;
            case Action::none: break;
            }
            return TRUE;
        case WM_COMMAND:
            switch (LOWORD(w)) {
            case IDC_OPEN: open(); return TRUE;
            case IDC_REFRESH: refresh(true); return TRUE;
            case IDC_LIMITS:
                TaskDialog(window_, nullptr, L"Agent Usage Monitor", L"Sources and limits",
                           wide(limits).c_str(), TDCBF_OK_BUTTON, TD_INFORMATION_ICON, nullptr);
                return TRUE;
            case IDC_EXIT: DestroyWindow(window_); return TRUE;
            case IDCANCEL: SendMessageW(window_, WM_CLOSE, 0, 0); return TRUE;
            default: break;
            }
            break;
        case WM_CLOSE:
            if (tray_.available()) {
                ShowWindow(window_, SW_HIDE);
            } else {
                DestroyWindow(window_);
            }
            return TRUE;
        case WM_DESTROY:
            tray_.detach();
            PostQuitMessage(0);
            break;
        default: break;
        }
        return FALSE;
    }
};

int runApp(HINSTANCE instance) {
    if (!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)) {
        MessageBoxW(nullptr, L"Unable to restrict DLL search paths.", L"Agent Usage Monitor", MB_ICONERROR);
        return 1;
    }
#ifdef AUM_WINUI
    if (runWinUI()) {
        return 0;
    }
#endif
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};
    Monitor monitor;
    if (!InitCommonControlsEx(&controls) || monitor.run(instance) != 0) {
        MessageBoxW(nullptr, L"Unable to open the window.", L"Agent Usage Monitor", MB_ICONERROR);
        return 1;
    }
    return 0;
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    int status = 1;
    contain("start", [&] { status = runApp(instance); }, [] {});
    return status;
}
