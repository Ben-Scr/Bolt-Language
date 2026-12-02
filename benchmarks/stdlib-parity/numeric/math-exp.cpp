#include <cmath>
#include <cstdint>
#include <iostream>

int main() {
    double sum = 0.0;
    for (int i = 1; i <= 4000000; ++i) {
        double x = static_cast<double>(i - 2000000) * (1.0 / 524288.0);
        sum += std::exp(x);
    }
    std::cout << static_cast<std::int64_t>(sum * 1000.0) << '\n';
}
