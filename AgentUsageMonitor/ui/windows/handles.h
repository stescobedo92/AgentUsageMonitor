#pragma once

#include "platform/resource.h"

#include <windows.h>

namespace aum {

using Icon = Unique<Closing<HICON, DestroyIcon>>;
using Bitmap = Unique<Closing<HBITMAP, DeleteObject>>;
using Font = Unique<Closing<HFONT, DeleteObject>>;
using Menu = Unique<Closing<HMENU, DestroyMenu>>;

// Converts a size designed for 96 dots per inch to the scale of the window.
inline int scaled(int size, HWND window) noexcept {
    return MulDiv(size, static_cast<int>(GetDpiForWindow(window)), 96);
}

} // namespace aum
