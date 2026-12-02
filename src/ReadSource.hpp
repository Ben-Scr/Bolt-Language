#pragma once
#include <istream>
#include <string>

namespace bolt {
inline std::string read_source_bytes(std::istream& input) {
    char buffer[8192];
    std::string source;
    while (input.read(buffer,sizeof buffer) || input.gcount())
        source.append(buffer,static_cast<std::size_t>(input.gcount()));
    return source;
}
}
