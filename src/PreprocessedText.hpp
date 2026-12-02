#pragma once
#include <bolt/Preprocessor.hpp>

namespace bolt {
std::string preprocess_text(std::string_view source, const std::string& filename,
                            const PreprocessorOptions& options);
}
