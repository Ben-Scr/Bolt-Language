#pragma once
#include <bolt/native/IR.hpp>

namespace bolt::ir {
// The CLI checks direct_requirement when it selects a backend. Reuse that
// decision only for the same, unmodified program.
Module lower_direct_program(const Program& program, LowerOptions options);
}
