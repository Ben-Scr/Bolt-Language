#pragma once
#include <bolt/Ast.hpp>

namespace bolt {
void bind_navigation_file(Program& program,std::string_view file);
void analyze_program(Program& program, bool require_entry, bool collect_references,
                     std::vector<Diagnostic>* missing_override_warnings = nullptr);
}
