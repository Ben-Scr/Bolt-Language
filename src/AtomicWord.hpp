#pragma once
#include <bolt/Ast.hpp>
#include <bolt/native/IR.hpp>
#include <optional>
#include <stdexcept>

namespace bolt {
// Only the embedded declarations have machine-atomic semantics. Use the same
// signature table for direct calls, address-taken methods and C++ emission.
inline std::optional<ir::Op> atomic_word_operation(const Class& owner,const Method& method) {
    if(owner.name!="Bolt.Runtime.AtomicOps" || owner.token.at.file!="<bolt-stdlib>/System/AtomicOps.bolt")
        return std::nullopt;
    if(method.id=="Load(ulong&,)")return ir::Op::AtomicLoad;
    if(method.id=="Exchange(ulong&,ulong,)")return ir::Op::AtomicExchange;
    if(method.id=="Add(ulong&,ulong,)")return ir::Op::AtomicAdd;
    if(method.id=="Cas(ulong&,ulong,ulong,)")return ir::Op::AtomicCompareExchange;
    throw std::logic_error("unknown compiler atomic word operation: "+method.id);
}
}
