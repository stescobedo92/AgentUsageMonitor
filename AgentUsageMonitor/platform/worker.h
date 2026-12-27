#pragma once

#include <atomic>
#include <chrono>
#include <concepts>
#include <cstdint>
#include <memory>
#include <thread>
#include <utility>
#include <version>
#ifdef __cpp_lib_jthread
#include <stop_token>
#endif

namespace aum {

// The part of std::jthread that this app uses. libc++ offers the original only as an
// experimental feature. Always compiled, so the tests cover it on every platform.
namespace fallback {

class StopToken {
public:
    StopToken() noexcept = default;
    [[nodiscard]] bool stop_requested() const noexcept { return flag_ && flag_->load(std::memory_order_acquire); }

private:
    friend class Worker;
    explicit StopToken(std::shared_ptr<const std::atomic<bool>> flag) noexcept : flag_(std::move(flag)) {}
    // Shared because a token may outlive the worker that issued it.
    std::shared_ptr<const std::atomic<bool>> flag_;
};

// Asks its thread to stop and waits for it on destruction and assignment.
class Worker {
public:
    Worker() noexcept = default;
    template<typename Work>
        requires(!std::same_as<std::remove_cvref_t<Work>, Worker>)
    explicit Worker(Work&& work)
        : flag_(std::make_shared<std::atomic<bool>>(false)),
          thread_(std::forward<Work>(work), StopToken(flag_)) {}
    Worker(Worker&&) noexcept = default;
    Worker& operator=(Worker&& other) noexcept {
        if (this != &other) {
            finish();
            flag_ = std::move(other.flag_);
            thread_ = std::move(other.thread_);
        }
        return *this;
    }
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;
    ~Worker() { finish(); }

    bool request_stop() noexcept { return flag_ && !flag_->exchange(true, std::memory_order_acq_rel); }

private:
    void finish() noexcept {
        if (thread_.joinable()) {
            request_stop();
            thread_.join();
        }
    }
    std::shared_ptr<std::atomic<bool>> flag_;
    std::thread thread_;
};

} // namespace fallback

#ifdef __cpp_lib_jthread
using StopToken = std::stop_token;
using Worker = std::jthread;
#else
using StopToken = fallback::StopToken;
using Worker = fallback::Worker;
#endif

// The time that the calling thread has used a processor. Waiting does not count. Zero when
// the system cannot tell. O(1).
[[nodiscard]] std::chrono::nanoseconds processorTime() noexcept;

} // namespace aum
