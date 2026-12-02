#include "Counter.hpp"
#include <limits>
#include <stdexcept>

namespace example {
std::atomic<std::uint32_t> Counter::live_{0};

Counter::Counter(std::int32_t initial) : value_(initial) {
    if (initial < 0) throw std::invalid_argument("Negative initial counter value");
    live_.fetch_add(1, std::memory_order_relaxed);
}

Counter::~Counter() noexcept {
    live_.fetch_sub(1, std::memory_order_relaxed);
}

std::int32_t Counter::add(std::int32_t delta) {
    const auto next = static_cast<std::int64_t>(value_) + delta;
    if (next < 0 || next > std::numeric_limits<std::int32_t>::max())
        throw std::out_of_range("Counter value out of range");
    value_ = static_cast<std::int32_t>(next);
    return value_;
}

std::uint32_t Counter::live_count() noexcept {
    return live_.load(std::memory_order_relaxed);
}
}
