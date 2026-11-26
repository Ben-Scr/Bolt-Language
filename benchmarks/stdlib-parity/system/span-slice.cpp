#include <cstdint>
#include <iostream>
#include <span>
#include <vector>

int main() {
    std::vector<int> storage(4136);
    for (int i = 0; i < static_cast<int>(storage.size()); ++i) storage[i] = (i * 7) & 65535;
    std::span<int> values(storage);
    int previous = 0;
    std::int64_t checksum = 0;
    for (int i = 0; i < 12000000; ++i) {
        int start = (i * 17 + previous) & 4095;
        int length = 8 + (i & 31);
        auto window = values.subspan(start, length);
        previous = (window[0] + window[window.size() - 1] + i) & 65535;
        window[0] = previous;
        checksum += previous;
    }
    for (int i = 0; i < static_cast<int>(storage.size()); ++i) checksum += std::int64_t(i + 1) * storage[i];
    std::cout << checksum << '\n';
}
