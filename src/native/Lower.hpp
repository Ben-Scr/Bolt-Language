#pragma once
#include <bolt/native/IR.hpp>
#include <bolt/native/Jit.hpp>
#include <functional>

namespace bolt {
// One closed CLI execution. The image owns both its statics and its source
// runtime. Embedding sessions continue to use their configured streams/hooks.
Program compile_jit_statements(std::string_view,const JitOptions&);
int run_standalone_jit(const Program&,const JitOptions&,const std::function<void()>& before_run);
}
namespace bolt::ir {
// The CLI checks direct_requirement when it selects a backend. Reuse that
// decision only for the same, unmodified program.
Module lower_direct_program(const Program& program, LowerOptions options);
}
