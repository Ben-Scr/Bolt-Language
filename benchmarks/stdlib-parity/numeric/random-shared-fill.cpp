#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>
#include <random>

int main() {
    thread_local std::mt19937_64 random(42);
    std::uniform_int_distribution<int> uniform(0, 999);
    std::array<int, 1000> values;
    std::int64_t sum = 0;
    int lower = 0;
    for (int batch = 0; batch < 16000; ++batch) {
        std::generate(values.begin(), values.end(), [&] { return uniform(random); });
        for (int draw : values) {
            if (draw < 0 || draw >= 1000) return 1;
            sum += draw;
            if (draw < 500) ++lower;
        }
    }
    if (sum < 499LL * 16000000 || sum > 500LL * 16000000) return 2;
    if (lower < 7984000 || lower > 8016000) return 3;
    std::cout << 16000000 << '\n';
}
