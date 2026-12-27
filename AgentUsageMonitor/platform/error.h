#pragma once

#include <exception>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

namespace aum {

// A failure of this app with a fixed text that is safe to show. Never add a path, a file
// name or input to the text.
class Error : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

#ifdef _WIN32
// Codes returned by COM and Windows Runtime calls. Plain Win32 codes use
// std::system_category(), which already describes them.
[[nodiscard]] const std::error_category& hresultCategory() noexcept;
#endif

// Explains an exception and its nested causes without private data. The text of foreign
// exceptions is dropped because it can contain paths. O(depth), at most 8 causes.
// Throws only std::bad_alloc.
[[nodiscard]] std::string describe(const std::exception& failure);

// Writes the exception being handled to the debugger (Windows) or the error output.
// `where` must be a fixed text. Thread-safe.
void logFailure(const char* where) noexcept;

// Runs code that a system library calls back. No exception passes into the caller's frames,
// which would be undefined behavior in C code. `recover` runs after a failure.
template<typename Work, typename Recover>
void contain(const char* where, Work&& work, Recover&& recover) noexcept {
    try {
        std::forward<Work>(work)();
        return;
    } catch (...) {
        logFailure(where);
    }
    try {
        std::forward<Recover>(recover)();
    } catch (...) {
        logFailure(where);
    }
}

} // namespace aum
