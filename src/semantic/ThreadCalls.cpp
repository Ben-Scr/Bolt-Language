#include "Analyzer.hpp"
#include "Substitution.hpp"
#include <bolt/Frontend.hpp>
#include <bolt/Types.hpp>
#include <algorithm>
#include <functional>

namespace bolt::semantic {

bool Analyzer::owns_thread_capture(const std::string& root) {
    std::unordered_set<std::string> visited;
    std::function<bool(const std::string&)> owned=[&](const std::string& type) {
        if(!visited.insert(type).second)return true;
        if(is_pointer(type)||is_reference(type)||type=="Arena")return false;
        if(is_optional(type)||is_array(type))return owned(element_type(type));
        auto* c=find_class(type);
        if(!c)return true;
        // These library handles retain their backing allocation on copy.
        if(library_class(*c)) {
            if(type=="Bolt.Runtime.ThreadHandle")return true;
            if(type=="Bolt.Runtime.IO.StreamHandle" && c->token.at.file=="<bolt-stdlib>/System/IO/StreamHandle.bolt")return true;
            if(capture_cell_type(type)||is_collection(type)||generic_base(type)=="System.Memory.Shared")
                return owned(generic_args(type).front());
        }
        if(c->is_native||c->is_interface)return false;
        prepare(*c);
        if(!c->base.empty()&&!owned(c->base))return false;
        return std::all_of(c->fields.begin(),c->fields.end(),[&](const Field& field) {
            return field.is_static||owned(field.type);
        });
    };
    return owned(root);
}

bool Analyzer::bind_thread_job(Expr& call,const std::vector<std::string>& explicit_types) {
    using K=Expr::Kind;
    auto& callable=*call.args[1];
    const auto at=callable.token;
    auto reject=[&](const std::string& message){throw Error(at.at,"Thread.Start "+message,"BLT2401");};
    auto require_owned=[&](const std::string& type){
        if(!owns_thread_capture(type))reject("cannot retain '"+type+"'; pass an owned value or a shared handle");
    };
    std::vector<Expr*> arguments;
    for(std::size_t i=2;i<call.args.size();++i)arguments.push_back(call.args[i].get());
    std::vector<std::string> inputs;
    std::string owner,handler="Invoke",method_id,receiver_type;
    ExprPtr receiver;
    std::string action;
    if(action_arity(callable.type)>=0)action=callable.type;
    else if(!callable.lambda && callable.type!="#method") {
        auto* c=find_class(callable.type);
        if(!c || (arguments.empty()&&!methods(*c,"Run").empty()))return false;
        if(function_type(callable.type))reject("requires a callback that returns void");
        // A concrete implementation can expose more than one Action interface.
        // Check the contracts against the supplied arguments before erasing it.
        for(auto [declaring,invoke]:methods(*c,"Invoke")) {
            std::vector<std::string> signature;
            if(invoke->parameters.size()!=arguments.size()||invoke->type!="void")continue;
            for(const auto& p:invoke->parameters)signature.push_back(p.type);
            if(!explicit_types.empty()&&signature!=explicit_types)continue;
            const auto contract=signature.empty()?"System.Action<>":generic_name("System.Action",signature);
            if(!derives(c->name,contract))continue;
            bool matches=true;
            for(std::size_t i=0;i<arguments.size();++i)
                if(!can_convert(signature[i],*arguments[i]))matches=false;
            if(!matches||action==contract)continue;
            if(!action.empty())reject("matches multiple Action interfaces; select the required Action signature");
            action=contract;
        }
        if(action.empty())return false;
    }
    const bool erased=!action.empty();
    if(callable.type=="#method") {
        auto candidates=methods(*find_class(callable.owner),callable.text);
        std::erase_if(candidates,[&](const auto& candidate){
            const auto& m=*candidate.second;
            return m.is_static!=callable.is_static || m.type!="void" ||
                   (!value_pack(m)&&m.parameters.size()!=arguments.size()) || variadic(m);
        });
        if(!explicit_types.empty()) {
            std::erase_if(candidates,[&](const auto& candidate){
                const auto& m=*candidate.second;
                if(!m.generic_parameters.empty()||!m.pack_parameter.empty())return false;
                if(m.parameters.size()!=explicit_types.size())return true;
                for(std::size_t i=0;i<explicit_types.size();++i)
                    if(m.parameters[i].type!=explicit_types[i])return true;
                return false;
            });
        }
        std::vector<std::string> types;
        for(const auto& t:callable.type_args)types.push_back(resolve(t,current_class,at));
        auto [c,m]=select(std::move(candidates),types,arguments,at);
        accessible(*c,m->is_public,m->is_protected,callable);
        owner=c->name;
        handler=m->name;
        method_id=m->id;
        for(const auto& parameter:m->parameters)inputs.push_back(parameter.type);
        if(!m->is_static) {
            if(callable.arrow)reject("cannot retain a pointer receiver; pass an owned receiver value");
            if(callable.kind==K::Member)receiver=std::move(callable.args.front());
            else {
                receiver=std::make_unique<Expr>(K::Name,at,"this");
                expression(*receiver);
            }
            receiver_type=receiver->type;
            require_owned(receiver_type);
        }
    } else {
        if(erased)inputs=generic_args(action);
        else {
            if(callable.lambda->parameters.size()!=arguments.size())reject("lambda parameter count does not match the supplied arguments");
            for(std::size_t i=0;i<arguments.size();++i) {
                const auto& p=callable.lambda->parameters[i];
                auto type=p.type.empty()?arguments[i]->type:resolve(p.type,current_class,p.name);
                if(p.type.empty()&&explicit_types.size()==arguments.size())type=explicit_types[i];
                if(type=="null"||type.starts_with('#'))reject("needs an explicit lambda parameter type for this argument");
                inputs.push_back(type);
            }
        }
        if(inputs.size()!=arguments.size())reject("callback parameter count does not match the supplied arguments");
        if(!erased)bind_lambda(callable,resolve(generic_name("System.Action",inputs),current_class,at),true);
        receiver_type=erased?action:callable.type;
        receiver=std::move(call.args[1]);
        owner=receiver_type;
    }
    if(!explicit_types.empty()&&explicit_types!=inputs)reject("type arguments must match the callback parameter types");
    for(const auto& input:inputs)require_owned(input);

    // A concrete job contains exactly the receiver (if any) and one value per
    // argument. Run binds normally on every backend, including the C++ emitter.
    const auto key=owner+"|"+handler+"|"+method_id+"|"+receiver_type+"|"+generic_name("args",inputs);
    std::uint64_t hash=14695981039346656037ull;
    for(unsigned char ch:key){hash^=ch;hash*=1099511628211ull;}
    const auto name="ThreadInvocation"+std::to_string(hash);
    const auto qualified="Bolt.Generated."+name;
    if(!find_class(qualified)) {
        Substitution types{{"HandlerOwner",owner}};
        std::string fields,parameters,initializers,actuals;
        auto slot=[&](const std::string& alias,const std::string& field,const std::string& type) {
            types[alias]=type;
            fields+=alias+" "+field+"; ";
            if(!parameters.empty()){parameters+=",";initializers+=",";}
            parameters+=alias+" in"+field;
            initializers+=field+"(in"+field+")";
        };
        if(receiver)slot("Receiver","callback",receiver_type);
        for(std::size_t i=0;i<inputs.size();++i) {
            const auto index=std::to_string(i),field="arg"+index;
            slot("Input"+index,field,inputs[i]);
            if(i)actuals+=",";
            actuals+=field;
        }
        const auto check=erased?"if(!callback.OwnsThreadCapture())throw System.InvalidOperationException(\"Thread.Start cannot retain a borrowed callback.\");":"";
        auto code="namespace Bolt.Generated; public sealed class "+name+" { private: "+fields+
            "public: "+name+"("+parameters+")"+(initializers.empty()?"":" : "+initializers)+"{"+check+"} "+
            "void Run(){"+(receiver?"callback.":"HandlerOwner.")+"BoundHandler("+actuals+");} }";
        auto generated=parse(code,"<bolt-generated>/"+name+".bolt",program.preprocessor);
        auto job=std::move(generated.classes.front());
        auto& target=*find_method(job,"Run")->body->statements.front()->expression->args.front();
        target.text=handler;
        target.callback_owner=owner;
        target.callback_method=method_id;
        job.delegate_owner=owner;
        job.delegate_method=target.text;
        job.reachable=true;
        substitute(job,types);
        append_class(std::move(job));
        prepare(program.classes.back());
    }
    auto job=std::make_unique<Expr>(K::Call,at);
    auto type=std::make_unique<Expr>(K::Name,at,qualified);
    expression(*type,true);
    job->args.push_back(std::move(type));
    if(receiver)job->args.push_back(std::move(receiver));
    for(std::size_t i=2;i<call.args.size();++i)job->args.push_back(std::move(call.args[i]));
    std::vector<Expr*> fields;
    for(std::size_t i=1;i<job->args.size();++i)fields.push_back(job->args[i].get());
    auto [c,ctor]=constructor(qualified,fields,at);
    job->binding=Expr::Binding::Construct;
    job->type=qualified;
    job->resolved=ctor->id;
    normalize_arguments(*c,*ctor,job->args,1);
    call.args.resize(1);
    call.args.push_back(std::move(job));
    return true;
}

} // namespace bolt::semantic
