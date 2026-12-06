#pragma once
#include <string>
#include <vector>

namespace bolt {
struct Program;
std::string emit_project_cpp(const Program& program,const std::string& name,
                             const std::vector<std::string>& dependencies);
}
