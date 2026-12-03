#pragma once
#include <bolt/Frontend.hpp>
#include <bolt/Types.hpp>

namespace bolt::editor_check {
struct StatementPrefix {
    std::size_t count,resume_offset;
};

// Called only after proving the method signature, project declarations and
// source bytes before first_changed match the last successful inspection.
inline StatementPrefix replace_body(Method& checked,const Method& parsed,std::size_t first_changed) {
    auto& old=*checked.body;
    const auto& fresh=*parsed.body;
    const auto& file=fresh.token.at.file;
    std::size_t count=0;
    while(count+1<old.statements.size() && count+1<fresh.statements.size()){
        const auto& local=*old.statements[count];
        const auto& next=*fresh.statements[count+1];
        if(local.kind!=Stmt::Kind::Variable || fresh.statements[count]->kind!=Stmt::Kind::Variable ||
           local.name!=fresh.statements[count]->name || !local.local_id || !(is_numeric(local.type)||local.type=="bool"))break;
        // The next real statement starts inside the identical prefix. The
        // parser therefore consumed this entire declaration in both versions.
        const auto& following=old.statements[count+1]->token.at;
        if(following.file!=file || next.token.at.file!=file || following.offset!=next.token.at.offset ||
           next.token.at.offset>first_changed)break;
        ++count;
    }
    if(!count){
        checked.body=clone(fresh);
        return {0,fresh.token.at.offset};
    }
    auto block=std::make_unique<Stmt>(Stmt::Kind::Block,fresh.token);
    block->statements.reserve(fresh.statements.size());
    for(std::size_t i=0;i<count;++i)block->statements.push_back(std::move(old.statements[i]));
    for(std::size_t i=count;i<fresh.statements.size();++i)block->statements.push_back(clone(*fresh.statements[i]));
    checked.body=std::move(block);
    return {count,fresh.statements[count]->token.at.offset};
}
}
