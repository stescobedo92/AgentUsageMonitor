#pragma once

#include "ui/report.h"

#include <windows.h>

namespace aum {

std::wstring wide(std::string_view text);
void setupList(HWND list);
void sizeColumns(HWND list);
bool displayList(HWND list, const Report& report, bool compact);

} // namespace aum
