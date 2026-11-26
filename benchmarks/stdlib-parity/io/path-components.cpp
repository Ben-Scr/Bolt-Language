#include <array>
#include <cstdint>
#include <filesystem>
#include <iostream>

int main() {
    namespace fs = std::filesystem;
    const std::array<fs::path, 4> roots{
#ifdef _WIN32
        "assets\\models\\lod0", "..\\cache\\frames", "C:\\engine\\scenes", "D:\\exports\\textures"
#else
        "assets/models/lod0", "../cache/frames", "/engine/scenes", "/exports/textures"
#endif
    };
    const std::array<fs::path, 8> names{
        "albedo.png", "car.body.mesh", "LICENSE", ".editorconfig",
        "scene-17.json", "terrain.data.bin", "report.csv", "notes."
    };
    const std::array<fs::path, 4> suffixes{".bin", ".cache", ".bak", ".log"};
    std::uint32_t state = 123;
    std::int64_t sum = 0;
    for (int i = 0; i < 65536; ++i) {
        state = state * 1664525u + 1013904223u;
        const auto root = (state >> 26) & 3u, name = (state >> 21) & 7u;
        const fs::path path = roots[root] / names[name];
        const auto file = path.filename(), stem = path.stem(), ext = path.extension();
        const auto parent = path.parent_path().filename();
        auto replacement = path;
        replacement.replace_extension(suffixes[(state >> 18) & 3u]);
        const auto changed = replacement.filename();
        if (file != names[name] || path.is_absolute() != (root >= 2)) return 1;
        sum += stem.native().size() * 17 + ext.native().size() * 31 + parent.native().size() * 43
             + changed.native().size() * 59 + parent.native().front() + changed.native().back();
    }
    std::cout << sum << '\n';
}
