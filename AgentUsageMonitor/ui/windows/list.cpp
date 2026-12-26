#include "list.h"

#include <commctrl.h>
#include <uxtheme.h>
#include <set>

namespace aum {

std::wstring wide(std::string_view text) {
    if (text.empty()) {
        return {};
    }
    const int bytes = static_cast<int>(text.size());
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), bytes, nullptr, 0);
    std::wstring result(size, L'\0');
    if (size > 0) {
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), bytes, result.data(), size);
    }
    return result;
}

void setupList(HWND list) {
    SetWindowTheme(list, L"Explorer", nullptr);
    ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    int index = 0;
    for (const auto* name : {L"Metric", L"Total", L"Unit"}) {
        LVCOLUMNW column{};
        column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
        column.pszText = const_cast<wchar_t*>(name);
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
            wchar_t title[128]{};
            LVGROUP prior{};
            prior.cbSize = sizeof(prior);
            prior.mask = LVGF_HEADER | LVGF_STATE;
            prior.stateMask = LVGS_COLLAPSED;
            prior.pszHeader = title;
            prior.cchHeader = 128;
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
            if (compact && !expanded.contains(heading)) {
                group.state |= LVGS_COLLAPSED;
            }
            if (ListView_InsertGroup(list, -1, &group) == -1) {
                return false;
            }
        }

        for (const auto& row : section.rows) {
            const bool missing = compact && row.unit.empty();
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

bool displayList(HWND list, const Report& report, bool compact) {
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    const bool success = populate(list, report, compact, true) || populate(list, report, compact, false);
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    RedrawWindow(list, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
    return success;
}

} // namespace aum
