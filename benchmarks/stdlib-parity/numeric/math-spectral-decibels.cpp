#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>

int main() {
    std::array<double, 1024> power{}, smoothed{};
    for (int bin = 0; bin < 1024; ++bin) {
        double amplitude = static_cast<double>(1 + ((bin * 317) & 1023)) / 1024.0;
        power[bin] = amplitude * amplitude;
    }
    double sum = 0.0;
    for (int frame = 0; frame < 4096; ++frame) {
        for (int bin = 0; bin < 1024; ++bin) {
            double previous = smoothed[bin];
            double next = previous + 0.125 * (power[(bin + frame) & 1023] - previous);
            smoothed[bin] = next;
            sum += 10.0 * std::log10(next);
        }
    }
    std::cout << static_cast<std::int64_t>(sum * 1000.0) << '\n';
}
