#pragma once

#include "ui/report.h"

#include <windows.h>

namespace aum {

// Empty when the text is not valid UTF-8. O(n).
[[nodiscard]] std::wstring wide(std::string_view text);
void setupList(HWND list);
void sizeColumns(HWND list);
// Replaces all rows. O(rows). False when the control refuses a row. After an exception the
// list is still usable but incomplete (basic guarantee).
[[nodiscard]] bool displayList(HWND list, const Report& report, bool compact);
// Changes only the cells that differ from the displayed report. Both must have the same
// layout. O(rows).
void updateList(HWND list, const Report& report, const Report& shown);

} // namespace aum
