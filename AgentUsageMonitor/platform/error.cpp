#include "platform/error.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <cstdio>
#endif

namespace aum {
namespace {
constexpr int maxCauses = 8;

std::string explain(const std::exception& failure) {
    if (const auto* own = dynamic_cast<const Error*>(&failure)) return own->what();
    if (const auto* system = dynamic_cast<const std::system_error*>(&failure)) {
        return std::string(system->code().category().name()) + " error " + std::to_string(system->code().value());
    }
    if (dynamic_cast<const std::bad_alloc*>(&failure)) return "out of memory";
    return "unexpected failure";
}

void explainAll(std::string& text, const std::exception& failure, int remaining) {
    text += explain(failure);
    if (remaining == 0) return;
    try {
        std::rethrow_if_nested(failure);
    } catch (const std::exception& cause) {
        text += ", caused by ";
        explainAll(text, cause, remaining - 1);
    } catch (...) {
        text += ", caused by an unknown failure";
    }
}

void write(const char* where, const char* reason) noexcept {
#ifdef _WIN32
    for (const auto* part : {"Agent Usage Monitor: ", where, ": ", reason, "\n"}) OutputDebugStringA(part);
#else
    static_cast<void>(std::fprintf(stderr, "Agent Usage Monitor: %s: %s\n", where, reason));
#endif
}

#ifdef _WIN32
class HresultCategory final : public std::error_category {
public:
    [[nodiscard]] const char* name() const noexcept override { return "HRESULT"; }
    [[nodiscard]] std::string message(int code) const override {
        // The system table also covers HRESULT values.
        return std::system_category().message(code);
    }
    [[nodiscard]] std::error_condition default_error_condition(int code) const noexcept override {
        if (code == E_OUTOFMEMORY) return std::errc::not_enough_memory;
        if (HRESULT_FACILITY(code) == FACILITY_WIN32) {
            return std::system_category().default_error_condition(HRESULT_CODE(code));
        }
        return {code, *this};
    }
};
#endif
} // namespace

#ifdef _WIN32
const std::error_category& hresultCategory() noexcept {
    static const HresultCategory category;
    return category;
}
#endif

std::string describe(const std::exception& failure) {
    std::string text;
    explainAll(text, failure, maxCauses);
    return text;
}

void logFailure(const char* where) noexcept {
    try {
        throw;
    } catch (const std::exception& failure) {
        try {
            write(where, describe(failure).c_str());
        } catch (const std::exception&) {
            write(where, "out of memory");
        }
    } catch (...) {
        write(where, "unknown failure");
    }
}

} // namespace aum
