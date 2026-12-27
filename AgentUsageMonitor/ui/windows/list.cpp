#include "list.h"
#include "platform/resource.h"

#include <commctrl.h>
#include <uxtheme.h>

#include <array>
#include <set>

namespace aum {

std::wstring wide(std::string_view text) {
    if (text.empty()) {
        return {};
    }
    const auto convert = [text](wchar_t* output, int size) {
        return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
                                   output, size);
    };
    std::wstring result(convert(nullptr, 0), L'\0');
    if (!result.empty()) {
        convert(result.data(), static_cast<int>(result.size()));
    }
    return result;
}

void setupList(HWND list) {
    SetWindowTheme(list, L"Explorer", nullptr);
    ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    int index = 0;
    for (const auto* name : {L"Metric", L"Value", L"Unit"}) {
        LVCOLUMNW column{};
        column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
        // The control copies the text and does not write to it.
        column.pszText = const_cast<wchar_t*>(name); // NOLINT(cppcoreguidelines-pro-type-const-cast)
        column.cx = 100;
        column.fmt = index == 1 ? LVCFMT_RIGHT : LVCFMT_LEFT;
        ListView_InsertColumn(list, index, &column);
        ++index;
    }
    sizeColumns(list);
}

void sizeColumns(HWND list) {
    RECT bounds{};
    GetClientRect(list, &bounds);
    const int available = bounds.right - GetSystemMetricsForDpi(SM_CXVSCROLL, GetDpiForWindow(list));
    if (available > 0) {
        ListView_SetColumnWidth(list, 0, available * 46 / 100);
        ListView_SetColumnWidth(list, 1, available * 31 / 100);
        ListView_SetColumnWidth(list, 2, available * 23 / 100);
    }
}

namespace {
bool populate(HWND list, const Report& report, bool compact, bool grouped) {
    std::set<std::wstring> expanded;
    if (compact && grouped) {
        for (int i = 0; i < ListView_GetGroupCount(list); ++i) {
            std::array<wchar_t, 128> title{};
            LVGROUP prior{};
            prior.cbSize = sizeof(prior);
            prior.mask = LVGF_HEADER | LVGF_STATE;
            prior.stateMask = LVGS_COLLAPSED;
            prior.pszHeader = title.data();
            prior.cchHeader = static_cast<int>(title.size());
            if (ListView_GetGroupInfoByIndex(list, i, &prior) && !(prior.state & LVGS_COLLAPSED)) {
                expanded.insert(prior.pszHeader);
            }
        }
    }
    ListView_EnableGroupView(list, FALSE);
    ListView_DeleteAllItems(list);
    ListView_RemoveAllGroups(list);
    int index = 0;
    int groupId = 0;
    for (const auto& section : report.sections) {
        ++groupId;
        const auto title = section.heading(compact);
        if (grouped) {
            // Comctl32 rejects LVIF_GROUPID when that group does not exist yet.
            auto heading = wide(title);
            LVGROUP group{};
            group.cbSize = sizeof(group);
            group.mask = LVGF_GROUPID | LVGF_HEADER | LVGF_STATE;
            group.iGroupId = groupId;
            group.pszHeader = heading.data();
            group.stateMask = LVGS_COLLAPSIBLE | LVGS_COLLAPSED;
            group.state = LVGS_COLLAPSIBLE;
            if (compact && !section.live && !expanded.contains(heading)) {
                group.state |= LVGS_COLLAPSED;
            }
            if (ListView_InsertGroup(list, -1, &group) == -1) {
                return false;
            }
        }

        for (const auto& row : section.rows) {
            const bool missing = compact && !section.live && row.unit.empty();
            auto metric = wide((grouped ? std::string{} : section.heading(true) + " · ") +
                               (missing ? row.amount : row.metric));
            auto amount = missing ? std::wstring{} : wide(row.amount);
            auto unitText = wide(row.unit);
            LVITEMW item{};
            item.mask = LVIF_TEXT | (grouped ? LVIF_GROUPID : 0);
            item.iItem = index++;
            item.iGroupId = groupId;
            item.pszText = metric.data();
            const int inserted = ListView_InsertItem(list, &item);
            if (inserted < 0) {
                return false;
            }
            ListView_SetItemText(list, inserted, 1, amount.data());
            ListView_SetItemText(list, inserted, 2, unitText.data());
        }
    }
    if (grouped && index > 0 && ListView_EnableGroupView(list, TRUE) == -1) {
        return false;
    }
    return ListView_GetItemCount(list) == index;
}
} // namespace

void updateList(HWND list, const Report& report, const Report& shown) {
    int index = 0;
    for (auto i = 0uz; i < report.sections.size(); ++i) {
        const auto& rows = report.sections[i].rows;
        for (auto j = 0uz; j < rows.size(); ++j, ++index) {
            const auto& old = shown.sections[i].rows[j];
            // The macro uses its text after the statement that receives it, so it must not be temporary.
            const auto change = [&](int column, const std::string& text) {
                auto value = wide(text);
                ListView_SetItemText(list, index, column, value.data());
            };
            if (rows[j].amount != old.amount) change(1, rows[j].amount);
            if (rows[j].unit != old.unit) change(2, rows[j].unit);
        }
    }
}

bool displayList(HWND list, const Report& report, bool compact) {
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    // Without this the list would stay frozen after a failure.
    const ScopeExit resume([list] {
        SendMessageW(list, WM_SETREDRAW, TRUE, 0);
        RedrawWindow(list, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
    });
    return populate(list, report, compact, true) || populate(list, report, compact, false);
}

} // namespace aum
