#pragma once
#include <bolt/Ast.hpp>

namespace bolt {
void analyze_program(Program& program, bool require_entry, bool collect_references,
                     std::vector<Diagnostic>* missing_override_warnings = nullptr);
}
