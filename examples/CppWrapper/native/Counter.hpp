#pragma once
#include <atomic>
#include <cstdint>

namespace example {
class Counter {
public:
    explicit Counter(std::int32_t initial);
    ~Counter() noexcept;
    Counter(const Counter&) = delete;
    Counter& operator=(const Counter&) = delete;

    std::int32_t add(std::int32_t delta);
    static std::uint32_t live_count() noexcept;

private:
    std::int32_t value_;
    static std::atomic<std::uint32_t> live_;
};
}
