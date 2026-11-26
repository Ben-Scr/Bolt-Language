#include <cstdint>
#include <iostream>
#include <thread>

struct Job {
    int seed;
    int* result;
    void operator()() const { *result = (seed * 31 + 17) & 1023; }
};

int main() {
    std::int64_t checksum = 0;
    for (int i = 0; i < 1536; ++i) {
        int result = -1;
        std::thread worker(Job{i, &result});
        worker.join();
        if (result < 0) return 1;
        checksum += std::int64_t(i + 1) * result;
    }
    std::cout << checksum << '\n';
}
