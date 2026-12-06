#pragma once
#include <bolt/Ast.hpp>

namespace bolt {
// These stdlib methods forward their single argument to a typed throw. Keeping
// the throw at the caller preserves the fault's source site on all backends.
inline const Expr* source_failure(const Class& owner, const Method& method) {
    if (owner.name != "Bolt.Runtime.Failure" || owner.token.at.file != "<bolt-stdlib>/System/Platform.bolt" ||
        method.parameters.size() != 1 || !method.body || method.body->statements.size() != 1) return nullptr;
    const auto& stmt = *method.body->statements[0];
    const auto* call = stmt.expression.get();
    if (stmt.kind != Stmt::Kind::Throw || !call || call->binding != Expr::Binding::Construct ||
        call->resolved.empty() || call->args.size() != 2) return nullptr;
    const auto& argument = *call->args[1];
    return argument.binding == Expr::Binding::Local && argument.local_id == method.parameters[0].local_id ? call : nullptr;
}
}
