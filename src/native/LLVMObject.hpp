#pragma once
#include <bolt/native/IR.hpp>
#include <string_view>

namespace bolt::native_backend {
std::vector<std::uint8_t> llvm_object_from_text(std::string_view text, const Options& options);
}
