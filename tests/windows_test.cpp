#include "ui/windows/list.h"

#include <commctrl.h>
#include <gtest/gtest.h>

namespace aum::test {
namespace {

class NativeList : public ::testing::Test {
protected:
    HWND list{};
    void SetUp() override {
        INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_LISTVIEW_CLASSES};
        ASSERT_TRUE(InitCommonControlsEx(&controls));
        list = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_POPUP | LVS_REPORT,
                               0, 0, 640, 480, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        ASSERT_NE(list, nullptr);
        setupList(list);
    }
    void TearDown() override {
        if (list) {
            DestroyWindow(list);
        }
    }

    std::wstring text(int index, int column) {
        wchar_t value[128]{};
        ListView_GetItemText(list, index, column, value, 128);
        return value;
    }
};

TEST_F(NativeList, GroupsActuallyContainVisibleRowsAfterRefresh) {
    const Report report{"", {{"Codex", "Codex · per thread", {{"Total", "42", "tokens"}}},
                             {"Claude", "Claude Code", {{"Input", "15", "tokens"}, {"Output", "7", "tokens"}}}}};
    for (int pass = 0; pass < 2; ++pass) {
        ASSERT_TRUE(displayList(list, report, false));
        EXPECT_TRUE(ListView_IsGroupViewEnabled(list));
        ASSERT_EQ(ListView_GetGroupCount(list), 2);
        ASSERT_EQ(ListView_GetItemCount(list), 3);
        EXPECT_EQ(text(0, 1), L"42");
        EXPECT_EQ(text(1, 0), L"Input");
        EXPECT_EQ(text(2, 1), L"7");
        EXPECT_EQ(text(2, 2), L"tokens");
        RECT rect{};
        ASSERT_TRUE(ListView_GetItemRect(list, 0, &rect, LVIR_BOUNDS));
        EXPECT_GT(rect.bottom, rect.top);
        EXPECT_LT(rect.top, 480);
    }
}

TEST_F(NativeList, CompactGroupsCollapseIndependentlyAndKeepTheirState) {
    const Report report{"", {{"Codex", "", {{"Total", "42", "tokens"}}},
                             {"Claude", "", {{"Input", "15", "tokens"}}}}};
    ASSERT_TRUE(displayList(list, report, true));
    EXPECT_NE(ListView_GetGroupState(list, 1, LVGS_COLLAPSED), 0u);
    EXPECT_NE(ListView_GetGroupState(list, 2, LVGS_COLLAPSED), 0u);
    ListView_SetGroupState(list, 1, LVGS_COLLAPSED, 0);
    ASSERT_TRUE(displayList(list, report, true));
    EXPECT_EQ(ListView_GetGroupState(list, 1, LVGS_COLLAPSED), 0u);
    EXPECT_NE(ListView_GetGroupState(list, 2, LVGS_COLLAPSED), 0u);
}

TEST_F(NativeList, UpdateChangesOnlyDifferentCells) {
    const Report before{"", {{"Codex", "", {{"Total", "42", "tokens"}}},
                             {"Claude", "", {{"Input", "15", "tokens"}, {"Output", "7", "tokens"}}}}};
    auto after = before;
    after.sections[1].rows[1].amount = "8";
    ASSERT_TRUE(displayList(list, before, true));
    ListView_SetItemState(list, 1, LVIS_SELECTED, LVIS_SELECTED);
    // Counts the changes that reach the control.
    int changes = 0;
    const auto count = [](HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR user) -> LRESULT {
        if (message == LVM_SETITEMTEXTW) ++*reinterpret_cast<int*>(user);
        return DefSubclassProc(window, message, w, l);
    };
    ASSERT_TRUE(SetWindowSubclass(list, count, 1, reinterpret_cast<DWORD_PTR>(&changes)));
    updateList(list, after, before);
    EXPECT_EQ(changes, 1);
    EXPECT_EQ(text(0, 1), L"42");
    EXPECT_EQ(text(1, 1), L"15");
    EXPECT_EQ(text(2, 1), L"8");
    EXPECT_EQ(ListView_GetSelectedCount(list), 1u);
    EXPECT_NE(ListView_GetGroupState(list, 2, LVGS_COLLAPSED), 0u);
    ASSERT_TRUE(RemoveWindowSubclass(list, count, 1));
}

TEST_F(NativeList, UnavailableSourceDoesNotRenderAsZero) {
    const Report report{"", {{"Gemini CLI", "Gemini CLI", {{"No source", "Unavailable", ""}}}}};
    ASSERT_TRUE(displayList(list, report, false));
    EXPECT_EQ(text(0, 1), L"Unavailable");
    EXPECT_EQ(text(0, 2), L"");
    ASSERT_TRUE(displayList(list, report, true));
    EXPECT_EQ(text(0, 0), L"Unavailable");
    ASSERT_TRUE(displayList(list, {}, true));
    EXPECT_EQ(ListView_GetItemCount(list), 0);
}

} // namespace
} // namespace aum::test
