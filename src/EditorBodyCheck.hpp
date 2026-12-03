#pragma once
#include "ParseCache.hpp"
#include "EditorStatementPrefix.hpp"
#include "ProjectInputs.hpp"
#include <limits>
#include "semantic/Analyzer.hpp"
#include <algorithm>

namespace bolt::editor_check {
// An ordinary method's body cannot change another method's signature. Restrict
// reuse to checked operations on application declarations and plain scalars:
// library reachability, generated declarations and backend requirements then
// depend only on the already-checked declaration contract.
using Names=std::unordered_set<std::string>;
using Callee=std::pair<std::string,std::string>;
// The first top-level statement calling each method is sufficient to prove
// which call witnesses survive when a checked prefix is reused.
using CallSites=std::map<Callee,std::size_t>;
inline bool scalar(std::string_view type) {
    return type=="int" || type=="uint" || type=="long" || type=="ulong" || type=="short" ||
        type=="ushort" || type=="byte" || type=="float" || type=="double" || type=="bool";
}
inline bool value(const std::string& type,const Names& names) {return scalar(type)||names.contains(type);}
inline bool ordinary(const Class& c,const Names& names) {
    if(c.is_host_library || c.is_native || c.is_global || c.is_interface ||
       c.is_abstract || c.is_struct || c.is_reflected || c.is_template_member || !c.declaring_type.empty() ||
       !c.base.empty() || !c.interfaces.empty() || !c.generic_parameters.empty() || !c.pack_parameter.empty() ||
       !c.constraints.empty() || !c.attributes.empty() || !c.payload_cases.empty())return false;
    for(const auto& p:c.properties)if(p.is_indexer || !p.parameters.empty() || !p.attributes.empty() || !value(p.type,names))return false;
    for(const auto& f:c.fields)if(!value(f.type,names) || f.initializer || f.constant || f.is_event ||
        !f.native_getter.empty() || !f.attributes.empty())return false;
    for(const auto& m:c.methods) {
        if(!m.body || (m.body->token.text!="{" && !m.is_getter && !m.is_setter) ||
           m.is_abstract || m.is_async || m.is_constructor || m.is_destructor || m.is_extern ||
           m.is_override || m.is_specialization || m.is_constant_template ||
           m.is_conversion || m.is_extension || m.is_default_implementation ||
           !m.attributes.empty() || !m.generic_parameters.empty() || !m.pack_parameter.empty() ||
           !m.operator_symbol.empty() || !m.constraints.empty() || !m.native_abi.empty())return false;
        for(const auto& a:m.parameters)if(a.pack || a.variadic || a.default_value || a.is_this)return false;
    }
    return true;
}
inline bool expression(const Expr& e,const Names& names,CallSites* calls,std::size_t statement) {
    using K=Expr::Kind;using B=Expr::Binding;
    if(e.lambda || e.arena || e.arrow || e.is_extension || !e.type_args.empty() ||
       !e.callback_owner.empty() || !e.constant_owner.empty())return false;
    switch(e.kind) {
    case K::Literal:
        if(e.token.kind!=Token::Kind::Number && e.text!="true" && e.text!="false")return false;
        break;
    case K::Name:case K::Member:case K::Call: break;
    case K::Binary:case K::Unary:case K::Assign:case K::Postfix:
        if(e.text!="+" && e.text!="-" && e.text!="*" && e.text!="/" && e.text!="%" && e.text!="=" &&
           e.text!="+=" && e.text!="-=" && e.text!="*=" && e.text!="/=" && e.text!="%=" &&
           e.text!="++" && e.text!="--" && e.text!="!" && e.text!="&&" && e.text!="||" &&
           e.text!="<" && e.text!=">" && e.text!="<=" && e.text!=">=" && e.text!="==" && e.text!="!=")return false;
        break;
    default:return false;
    }
    if(calls) {
        switch(e.binding) {
        case B::None:case B::Local:case B::This: break;
        case B::Field:case B::Method:case B::Class: if(!names.contains(e.owner))return false;break;
        default:return false;
        }
        if(!value(e.type,names) && e.type!="void" && e.type!="#method" &&
           !(e.binding==B::Class && names.contains(e.owner)))return false;
        if(e.kind==K::Call && e.binding==B::Method)calls->try_emplace({e.owner,e.resolved},statement);
    }
    for(const auto& child:e.args)if(!expression(*child,names,calls,statement))return false;
    return true;
}
inline bool body(const Stmt& s,const Names& names,CallSites* calls,std::size_t statement=0) {
    using K=Stmt::Kind;
    switch(s.kind) {
    case K::Block:case K::Declarations:case K::Expression:case K::Return:case K::If:case K::While:
    case K::For:case K::Break:case K::Continue:case K::Empty:break;
    case K::Variable:
        if(calls && (!value(s.type,names) || (!scalar(s.type)&&!s.expression)))return false;
        break;
    default:return false;
    }
    for(auto* e:{s.expression.get(),s.condition.get(),s.increment.get()})if(e&&!expression(*e,names,calls,statement))return false;
    for(auto* n:{s.init.get(),s.body.get(),s.alternative.get()})if(n&&!body(*n,names,calls,statement))return false;
    for(const auto& n:s.statements)if(!body(*n,names,calls,statement))return false;
    return true;
}
inline bool check_statements(const Stmt& block,std::size_t first,const Names& names,CallSites* calls) {
    if(block.kind!=Stmt::Kind::Block)return false;
    for(auto i=first;i<block.statements.size();++i)
        if(!body(*block.statements[i],names,calls,i))return false;
    return true;
}
inline std::size_t body_end(const std::string& file,const std::string& source,std::size_t open) {
    if(open>=source.size()||source[open]!='{')return source.npos;
    // Both buffers have already been parsed. Bare braces delimit the method
    // unless a quote or comment requires the compiler's lexical state.
    unsigned nesting=1;
    for(auto at=open+1;at<source.size();++at){
        const char ch=source[at];
        if(ch=='{')++nesting;
        else if(ch=='}'){if(!--nesting)return at+1;}
        else if(ch=='"'||ch=='\''||(ch=='/'&&at+1<source.size()&&(source[at+1]=='/'||source[at+1]=='*')))break;
    }
    const auto stream=navigation_tokens(file,source);
    const auto& tokens=*stream;
    auto it=std::lower_bound(tokens.begin(),tokens.end(),open,[](const Token& t,std::size_t offset){return t.at.offset<offset;});
    if(it==tokens.end() || it->at.offset!=open || it->text!="{")return std::string::npos;
    int depth=0;
    for(;it!=tokens.end();++it)if(it->kind==Token::Kind::Symbol) {
        if(it->text=="{")++depth;
        if(it->text=="}"&&--depth==0)return it->at.offset+1;
    }
    return std::string::npos;
}
struct BodyEdit {
    const Method* method;
    std::size_t old_end,new_end,first_changed;
};
inline std::optional<BodyEdit> one_body_changed(const Program& prior,const Program& fresh,const Program& syntax,const std::string& file) {
    const auto& before=prior.active_sources.at(file);
    const auto& after=fresh.active_sources.at(file);
    const auto& raw_before=prior.sources.at(file);
    const auto& raw_after=fresh.sources.at(file);
    auto common_prefix=[](const auto& a,const auto& b){
        return static_cast<std::size_t>(std::mismatch(a.begin(),a.end(),b.begin(),b.end()).first-a.begin());
    };
    // Conditional compilation preserves offsets. Require both the physical
    // edit and any change to the selected branches to fit inside the body.
    const auto changed=std::min(common_prefix(raw_before,raw_after),common_prefix(before,after));
    const Method* method=nullptr;
    for(const auto& c:syntax.classes)for(const auto& m:c.methods)if(m.token.at.file==file && m.body && m.body->token.text=="{" &&
        m.body->token.at.offset<changed && (!method || method->body->token.at.offset<m.body->token.at.offset))method=&m;
    if(!method)return {};
    const auto open=method->body->token.at.offset;
    const auto old_end=body_end(file,before,open);
    const auto new_end=body_end(file,after,open);
    if(old_end==before.npos || new_end==after.npos || changed>=old_end || changed>=new_end ||
       std::string_view(before).substr(old_end)!=std::string_view(after).substr(new_end) ||
       std::string_view(raw_before).substr(old_end)!=std::string_view(raw_after).substr(new_end))return {};
    return BodyEdit{method,old_end,new_end,changed};
}
// The map belongs to exactly one checked Program. Full checks and failed
// candidates drop it with that inspection. It records call witnesses from
// independently checked methods, so deleting a call cannot silently keep
// a method reachable after its last reference disappears.
struct State {
    Names names;
    std::set<Callee> callable;
    std::unordered_set<const Method*> movable;
    std::unordered_map<const Method*,CallSites> methods;
    std::map<Callee,std::size_t> callers;
    std::size_t next_id=std::numeric_limits<std::size_t>::max()/2;
    bool known(const CallSites& calls) const {
        return std::all_of(calls.begin(),calls.end(),[&](const auto& site){return callable.contains(site.first);});
    }
};
inline std::shared_ptr<State> qualified(const Program& prior,const ProjectSyntax& syntax) {
    auto state=std::make_shared<State>();
    Names physical;
    for(const auto* file:syntax.files)for(const auto& c:file->classes)physical.insert(c.name);
    for(const auto& c:prior.classes)
        if(physical.contains(c.name) && ordinary(c,physical))state->names.insert(c.name);
    for(const auto& c:prior.classes)if(state->names.contains(c.name))for(const auto& method:c.methods) {
        // Getters participate in whole-project readonly receiver inference.
        // An ordinary edit can retain their checked trees but cannot rebind one.
        if(method.analyzed && !method.is_getter && !method.is_setter && (method.type=="void"||value(method.type,state->names)) &&
            std::all_of(method.parameters.begin(),method.parameters.end(),[&](const auto& p){return value(p.type,state->names);}))
            state->callable.emplace(c.name,method.id);
        // A method with a complex receiver/parameter can retain its already
        // checked bindings. Rebase only trees whose physical token fields are
        // all visited by Shift (including lowered getter calls).
        if(method.analyzed && body(*method.body,state->names,nullptr))state->movable.insert(&method);
    }
    for(const auto& c:prior.classes)if(state->names.contains(c.name))for(const auto& method:c.methods) {
        CallSites calls;
        if(!state->callable.contains({c.name,method.id}) || !check_statements(*method.body,0,state->names,&calls) ||
           !state->known(calls))continue;
        for(const auto& [target,at]:calls)++state->callers[target];
        state->methods.emplace(&method,std::move(calls));
    }
    return state;
}
struct Shift {
    Location old_end,new_end;
    static Location end(const Location& start,const std::string& source,std::size_t offset) {
        auto result=start;
        for(auto i=start.offset;i<offset;++i) {
            if(source[i]=='\n'){++result.line;result.column=1;}else ++result.column;
        }
        result.offset=offset;
        return result;
    }
    bool moves() const {return old_end.offset!=new_end.offset || old_end.line!=new_end.line || old_end.column!=new_end.column;}
    void update(Location& at) const {
        if(at.file!=old_end.file || at.offset<old_end.offset)return;
        if(at.line==old_end.line)at.column+=new_end.column-old_end.column;
        at.line+=new_end.line-old_end.line;
        at.offset=new_end.offset+(at.offset-old_end.offset);
    }
    void update(Expr& e) const {
        update(e.token.at);update(e.constant_token.at);
        for(auto& child:e.args)update(*child);
    }
    void update(Stmt& s) const {
        update(s.token.at);update(s.name_token.at);
        for(auto* e:{s.expression.get(),s.condition.get(),s.increment.get()})if(e)update(*e);
        for(auto* child:{s.init.get(),s.body.get(),s.alternative.get()})if(child)update(*child);
        for(auto& child:s.statements)update(*child);
    }
};
inline bool rebind(Program& prior,const Program& fresh,const ProjectSyntax& syntax,std::shared_ptr<State>& saved) {
    if(fresh.dependencies!=prior.dependencies || fresh.external_sources!=prior.external_sources ||
       fresh.selected_entry!=prior.selected_entry || fresh.project_identity!=prior.project_identity ||
       fresh.library_mode!=prior.library_mode || fresh.prelude_enabled!=prior.prelude_enabled ||
       preprocessor_identity(fresh.preprocessor)!=preprocessor_identity(prior.preprocessor))return false;
    const std::string* changed=nullptr;
    for(const auto& [file,source]:fresh.sources) {
        auto it=prior.sources.find(file);
        if(it==prior.sources.end() || preprocessor_identity(fresh.source_preprocessors.at(file))!=
            preprocessor_identity(prior.source_preprocessors.at(file)))return false;
        if(it->second!=source){if(changed)return false;changed=&file;}
    }
    // A batch of insertions and deletions can end at the already checked
    // version. Project membership, options and every file were verified above.
    if(!changed)return true;
    const auto& file=*changed;
    const auto tree=std::find_if(syntax.files.begin(),syntax.files.end(),[&](const auto* p){return p->sources.contains(file);});
    if(tree==syntax.files.end())return false;
    const auto& file_syntax=**tree;
    const auto edit=one_body_changed(prior,fresh,file_syntax,file);
    if(!edit)return false;
    auto state=saved?saved:qualified(prior,syntax);
    if(std::numeric_limits<std::size_t>::max()-state->next_id<fresh.sources.at(file).size()+1)return false;
    const auto& parsed=*edit->method;
    const auto& start=parsed.body->token.at;
    const Shift shift{Shift::end(start,prior.sources.at(file),edit->old_end),
                      Shift::end(start,fresh.sources.at(file),edit->new_end)};
    const bool relocate=shift.moves();
    Class* owner=nullptr;Method* target=nullptr;
    // Declarations in other files retain their complete bound ASTs, including
    // complex helpers, imports and library calls. A generated copy with a
    // physical origin in the edited file still requires the complete compiler.
    for(const auto& e:prior.enums)if(e.token.at.file==file)return false;
    for(const auto& c:prior.concepts)if(c.token.at.file==file)return false;
    for(auto& c:prior.classes) {
        if(c.token.at.file!=file){
            for(const auto& m:c.methods)if(m.token.at.file==file)return false;
            continue;
        }
        const auto* declaration=file_syntax.find_class(c.name);
        if(!declaration || !state->names.contains(c.name) || declaration->methods.size()!=c.methods.size() ||
           declaration->fields.size()!=c.fields.size() || declaration->properties.size()!=c.properties.size())return false;
        std::size_t ordinal=0;
        for(auto& m:c.methods) {
            const auto& original=declaration->methods[ordinal++];
            if(m.token.at.file!=file || m.name!=original.name)return false;
            if(m.token.at.offset==parsed.token.at.offset) {
                if(target || m.name!=parsed.name || !state->methods.contains(&m))return false;
                owner=&c;target=&m;
            }
            if(relocate && m.token.at.offset>=edit->old_end && !state->movable.contains(&m))return false;
        }
    }
    if(!target)return false;
    // A type syntax token in the new body must resolve through ordinary
    // declarations. The conventional compiler checks other forms, including
    // template accessibility and generated annotations.
    for(const auto& type:file_syntax.source_types)if(type.token.at.file==file && type.token.at.offset>=start.offset &&
        type.token.at.offset<edit->new_end && !scalar(type.name) && !state->names.contains(type.name) &&
        !state->names.contains(owner->namespace_name+"."+type.name))return false;
    if(relocate) {
        for(auto& c:prior.classes)if(c.token.at.file==file) {
            shift.update(c.token.at);
            for(auto& f:c.fields)shift.update(f.token.at);
            for(auto& property:c.properties)shift.update(property.token.at);
            for(auto& m:c.methods)if(m.token.at.offset>=edit->old_end) {
                shift.update(m.token.at);
                for(auto& p:m.parameters){shift.update(p.token.at);shift.update(p.name_token.at);}
                shift.update(*m.body);
            }
        }
        for(auto& i:prior.imports)shift.update(i.token.at);
    }
    const auto prefix=replace_body(*target,parsed,edit->first_changed);
    if(!check_statements(*parsed.body,prefix.count,state->names,nullptr))return false;
    target->analyzed=false;
    const auto begin=prefix.count?prefix.resume_offset:start.offset;
    auto in_old_suffix=[&](const Location& at){return at.file==file && at.offset>=begin && at.offset<edit->old_end;};
    // A reference outside the replaced statements cannot keep pointing inside
    // them. Discarding the tentative generation is safe at any proof failure.
    auto& references=prior.semantic_references;
    auto output=references.begin();
    for(auto input=references.begin();input!=references.end();++input) {
        if(in_old_suffix(input->token.at))continue;
        if(in_old_suffix(input->declaration))return false;
        if(relocate){shift.update(input->declaration);shift.update(input->token.at);}
        if(input!=output)*output=std::move(*input);
        ++output;
    }
    references.erase(output,references.end());
    // Preserve parser annotation order and reuse storage on the usual
    // identifier/member edit, where the annotation count remains unchanged.
    auto& types=prior.source_types;
    auto first=std::find_if(types.begin(),types.end(),[&](const auto& t){return t.token.at.file==file;});
    auto last=std::find_if(first,types.end(),[&](const auto& t){return t.token.at.file!=file;});
    auto src=file_syntax.source_types.begin();
    auto end=file_syntax.source_types.end();
    if(std::find_if(last,types.end(),[&](const auto& t){return t.token.at.file==file;})!=types.end())return false;
    if(last-first==end-src)std::copy(src,end,first);
    else {auto pos=types.erase(first,last);types.insert(pos,src,end);}
    prior.sources.at(file)=fresh.sources.at(file);
    prior.active_sources.at(file)=fresh.active_sources.at(file);
    const auto class_count=prior.classes.size(), enum_count=prior.enums.size(), features=prior.cpp_features.size();
    semantic::Analyzer(prior).recheck_editor(*owner,*target,begin,edit->new_end,prefix.count,state->next_id);
    auto& old=state->methods.at(target);
    CallSites selected;
    for(const auto& site:old)if(site.second<prefix.count)selected.insert(site);
    if(prior.classes.size()!=class_count || prior.enums.size()!=enum_count || prior.cpp_features.size()!=features ||
       !check_statements(*target->body,prefix.count,state->names,&selected) ||
       !state->known(selected))return false;
    for(const auto& [callee,at]:old)if(!selected.contains(callee)&&state->callers.at(callee)==1)return false;
    for(const auto& [callee,at]:old)--state->callers.at(callee);
    for(const auto& [callee,at]:selected)++state->callers[callee];
    old=std::move(selected);
    saved=std::move(state);
    return true;
}
}
