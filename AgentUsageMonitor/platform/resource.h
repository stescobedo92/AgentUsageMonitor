#pragma once

#include <type_traits>
#include <utility>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace aum {

// Traits for resources whose empty value is zero and whose release takes one argument.
template<typename T, auto Close>
struct Closing {
    using type = T;
    static constexpr T empty() noexcept { return T{}; }
    static void close(T value) noexcept { static_cast<void>(Close(value)); }
};

// Sole owner of one system resource. Move-only. A moved-from object is empty and reusable.
// Every member is O(1) and never throws.
template<typename Traits>
class Unique {
public:
    using type = typename Traits::type;

    Unique() noexcept = default;
    explicit Unique(type value) noexcept : value_(value) {}
    Unique(Unique&& other) noexcept : value_(other.release()) {}
    Unique& operator=(Unique&& other) noexcept {
        reset(other.release());
        return *this;
    }
    Unique(const Unique&) = delete;
    Unique& operator=(const Unique&) = delete;
    ~Unique() { reset(); }

    [[nodiscard]] type get() const noexcept { return value_; }
    explicit operator bool() const noexcept { return value_ != Traits::empty(); }
    // The caller becomes the owner.
    [[nodiscard]] type release() noexcept { return std::exchange(value_, Traits::empty()); }
    void reset(type value = Traits::empty()) noexcept {
        if (const auto old = std::exchange(value_, value); old != Traits::empty()) Traits::close(old);
    }

private:
    type value_ = Traits::empty();
};

#ifndef _WIN32
struct DescriptorTraits {
    using type = int;
    static constexpr int empty() noexcept { return -1; }
    static void close(int value) noexcept { static_cast<void>(::close(value)); }
};
using Descriptor = Unique<DescriptorTraits>;
#endif

// Runs an action when the scope ends, also after an exception. The action must not throw.
template<typename Action>
class [[nodiscard]] ScopeExit {
public:
    explicit ScopeExit(Action action) noexcept(std::is_nothrow_move_constructible_v<Action>)
        : action_(std::move(action)) {}
    ScopeExit(const ScopeExit&) = delete;
    ScopeExit& operator=(const ScopeExit&) = delete;
    ScopeExit(ScopeExit&&) = delete;
    ScopeExit& operator=(ScopeExit&&) = delete;
    ~ScopeExit() {
        if (active_) action_();
    }
    // Keeps the result of a finished operation. Used to roll back unless everything succeeded.
    void dismiss() noexcept { active_ = false; }

private:
    Action action_;
    bool active_ = true;
};

} // namespace aum
