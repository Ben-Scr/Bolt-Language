#include "Lowering.hpp"
#include <bolt/Value.hpp>
#include <bit>

namespace bolt::ir::lowering {

const Expr* local_append_suffix(const Expr& assignment) {
    if (assignment.kind != K::Assign || assignment.binding != B::None) return nullptr;
    const auto& local = *assignment.args[0];
    const auto& value = *assignment.args[1];
    if (local.kind != K::Name || local.binding != B::Local || local.type != "string" ||
        is_reference(local.declared_type)) return nullptr;
    if (assignment.text == "+=" && value.type == "string") return &value;
    if (assignment.text != "=" || value.kind != K::Binary || value.binding != B::None || value.text != "+")
        return nullptr;
    const auto& prefix = *value.args[0];
    return prefix.kind == K::Name && prefix.binding == B::Local && prefix.local_id == local.local_id &&
           value.args[1]->type == "string" ? value.args[1].get() : nullptr;
}

// These tests return a canonical bool. Evaluating a second test eagerly
// cannot call user code, dereference an alias, or fail a checked conversion.
static bool simple_integer_test(const Expr& e) {
    if (e.kind!=K::Binary || e.binding!=B::None || e.args.size()!=2) return false;
    if (e.text!="==" && e.text!="!=" && e.text!="<" && e.text!="<=" && e.text!=">" && e.text!=">=") return false;
    const auto& left=*e.args[0];
    const auto& right=*e.args[1];
    const auto plain=[](const Expr& operand) {
        return operand.kind==K::Literal ||
               (operand.kind==K::Name && operand.binding==B::Local && !is_reference(operand.declared_type));
    };
    return is_integer(left.type) && left.type==right.type && plain(left) && plain(right);
}

// All byte ranges stay alive until the join. A call or overloaded operation
// could mutate an earlier operand, so keep ordinary evaluation for those.
static bool collect_concat_parts(const Expr& e, std::vector<const Expr*>& parts) {
    if (e.type != "string") return false;
    if (e.kind == K::Binary && e.binding == B::None && e.text == "+")
        return collect_concat_parts(*e.args[0],parts) && collect_concat_parts(*e.args[1],parts);
    if (!cannot_change_string(e)) return false;
    parts.push_back(&e);
    return true;
}

// A joined local can use frame storage only when its sole borrow is another
// local and all uses of that pointer read individual bytes by value.
static const Expr* local_byte_borrow(const Stmt& scope, std::size_t start, std::size_t text_id) {
    using S = Stmt::Kind;
    auto local = [](const Expr& e,std::size_t id) {
        return e.kind == K::Name && e.binding == B::Local && e.local_id == id;
    };
    const Stmt* borrow = nullptr;
    for (auto i = start; i < scope.statements.size(); ++i) {
        const auto& s = *scope.statements[i];
        const auto* e = s.expression.get();
        if (s.kind == S::Variable && s.type == "byte*" && e && e->kind == K::Call &&
            e->binding == B::Method && !e->is_extension && e->owner == "Bolt.Runtime.NativeString" &&
            e->args.size() == 3 && e->args[0]->text == "Bytes" && local(*e->args[1],text_id) &&
            e->args[2]->kind == K::Name && e->args[2]->binding == B::Local &&
            !is_reference(e->args[2]->declared_type)) {
            borrow = &s;
            break;
        }
    }
    if (!borrow) return nullptr;
    auto safe = [&](auto&& visit,const Expr& e,bool by_value) -> bool {
        if (e.kind == K::Index && e.binding == B::None && e.args.size() == 2 &&
            local(*e.args[0],borrow->local_id))
            return by_value && e.type == "byte" && visit(visit,*e.args[1],true);
        if (e.kind == K::Lambda || local(e,text_id) || local(e,borrow->local_id)) return false;
        if (e.arena && !visit(visit,*e.arena,false)) return false;
        for (std::size_t i = 0; i < e.args.size(); ++i) {
            const bool scalar = e.binding == B::None &&
                ((e.kind == K::Binary && e.text != "," && e.text != "??" &&
                  (is_numeric(e.type) || e.type == "bool")) ||
                 (e.kind == K::Assign && i == 1 && is_numeric(e.type)));
            if (!visit(visit,*e.args[i],scalar)) return false;
        }
        return true;
    };
    auto statement = [&](auto&& visit,const Stmt& s) -> bool {
        if (&s == borrow) return true;
        if (s.expression && !safe(safe,*s.expression,s.kind == S::Variable &&
                                 !is_reference(s.type) && is_numeric(s.type))) return false;
        for (const auto* e : {s.condition.get(),s.increment.get()})
            if (e && !safe(safe,*e,false)) return false;
        for (const auto* child : {s.init.get(),s.body.get(),s.alternative.get()})
            if (child && !visit(visit,*child)) return false;
        return std::all_of(s.statements.begin(),s.statements.end(),[&](const auto& child){ return visit(visit,*child); });
    };
    if (std::all_of(scope.statements.begin()+start,scope.statements.end(),
                    [&](const auto& s){ return statement(statement,*s); })) return borrow->expression.get();
    return nullptr;
}

void Builder::copy_frame_part(Reg to,Reg from,Reg size) {
    const auto copied = block(), big = block(), small = block();
    branch(cmp("ule",size,integer(Type::I64,8)),small,big);
    current = big;
    call("br_memory_move",Type::Void,{context,site(),to,from,size},false);
    fn.blocks[current].code.back().disjoint_copy = true;
    jump(copied);
    current = small;
    // Copy both ends at a width that fits. For two through eight bytes these ranges cover
    // the whole fragment without reading beyond either endpoint.
    for (auto width : {4u,2u,1u}) {
        const auto word = width == 4 ? Type::I32 : width == 2 ? Type::I16 : Type::I8;
        const auto apply = block(), tail = block();
        const auto bytes = integer(Type::I64,width);
        branch(cmp("uge",size,bytes),apply,tail);
        current = apply;
        store(to,load(word,from));
        if (width > 1) {
            const auto last = instruction(Op::Sub,Type::I64,{size,bytes});
            store(instruction(Op::Offset,Type::Ptr,{to,last}),
                  load(word,instruction(Op::Offset,Type::Ptr,{from,last})));
        }
        jump(copied);
        current = tail;
    }
    jump(copied);
    current = copied;
}

// Copy into the fresh frame payload while each part fits. A partial scratch
// buffer is private, so the ordinary owning join can retry unchanged on overflow.
Reg Builder::frame_byte_join(Reg headers,std::size_t count,Reg result,Reg scratch,std::size_t capacity) {
    const auto slow = block(), done = block();
    const auto output = offset(scratch,sizeof(BrTextHeader));
    const auto selected = alloc(lower.layout("null").size,false);
    const auto limit = integer(Type::I64,capacity);
    auto used = integer(Type::I64,0);
    for (std::size_t i = 0; i < count; ++i) {
        const auto header = text_header(load(Type::Ptr,offset(headers,i*lower.layout("null").size)));
        const auto size = load(Type::I64,offset(header,offsetof(BrTextHeader,size)));
        const auto fits = block();
        branch(cmp("ule",size,instruction(Op::Sub,Type::I64,{limit,used})),fits,slow);
        current = fits;
        const auto to = instruction(Op::Offset,Type::Ptr,{output,used});
        const auto from = load(Type::Ptr,offset(header,offsetof(BrTextHeader,data)));
        copy_frame_part(to,from,size);
        used = instruction(Op::Add,Type::I64,{used,size});
    }
    store(instruction(Op::Offset,Type::Ptr,{output,used}),integer(Type::I8,0));
    store(offset(scratch,offsetof(BrTextHeader,data)),output);
    store(offset(scratch,offsetof(BrTextHeader,size)),used);
    store(selected,scratch);
    jump(done);
    current = slow;
    const auto parts = integer(Type::I64,count);
    if (lower.core()) {
        const auto fallback = lower.core_call(*this,"JoinTextParts",Type::Ptr,
            {context,site(),result,headers,parts,scratch,limit},true);
        store(selected,fallback);
    } else {
        call("br_concat_parts",Type::Void,{context,site(),result,headers,parts});
        store(selected,load(Type::Ptr,result));
    }
    jump(done);
    current = done;
    return load(Type::Ptr,selected);
}

bool Builder::inline_byte_join(const std::vector<const Expr*>& parts) {
    const auto short_part = [&](const Expr* part) {
        if (part->kind == K::Literal) return literal_value(*part).as_string().size() <= 8;
        const auto* array = private_array(*part);
        return array && array->short_text_literals;
    };
    return !lower.core() ||
        (parts.size() <= 8 && std::all_of(parts.begin(),parts.end(),short_part));
}

Value Builder::join_strings(const std::vector<const Expr*>& parts,const Location& location,const Expr* borrow) {
    const auto headers = alloc(parts.size() * lower.layout("null").size,false);
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const auto& part = *parts[i];
        const auto header = part.kind == K::Literal ?
            address(lower.text_literal(literal_value(part).as_string())) :
            load(Type::Ptr,expression(part).value);
        store(offset(headers,i * lower.layout("null").size),header);
    }
    const auto result = temp("string");
    at = location;
    const auto count = integer(Type::I64,parts.size());
    if (borrow) {
        // The owning result tracks only the heap fallback. A stack header
        // never enters normal string copy, assignment or destruction.
        // Inline short fragments from literals or private, read-only literal tables.
        // Keep the shared copy loop for standalone joins with unknown fragment sizes.
        const bool inline_join = inline_byte_join(parts);
        // The inline path holds up to eight 8-byte fragments. Variable-sized
        // standalone joins have up to 256 payload bytes in each of eight frame slots.
        const std::size_t capacity = inline_join ? 64 : 256;
        const auto scratch = alloc(sizeof(BrTextHeader) + capacity + 1,false);
        Reg header;
        if (inline_join) header = frame_byte_join(headers,parts.size(),result,scratch,capacity);
        else if (const auto cache = join_cache_slots.find(borrow); cache != join_cache_slots.end())
            header = lower.core_call(*this,"JoinCachedTextParts",Type::Ptr,
                {context,site(),result,headers,count,scratch,integer(Type::I64,capacity),cache->second},true);
        else header = lower.core_call(*this,"JoinTextParts",Type::Ptr,
            {context,site(),result,headers,count,scratch,integer(Type::I64,capacity)},true);
        const auto borrowed = alloc(lower.layout("null").size,false);
        store(borrowed,header);
        return {"string",borrowed};
    }
    if (lower.core()) lower.core_call(*this,"ConcatParts",Type::Void,{context,site(),result,headers,count},true);
    else call("br_concat_parts",Type::Void,{context,site(),result,headers,count});
    return {"string",result};
}

// The value of a newly declared local is unobservable between consecutive
// appends whose operands only read other values. Evaluate those reads in order.
static std::size_t join_inputs(const Stmt& scope,std::size_t start,std::vector<const Expr*>& parts) {
    using S = Stmt::Kind;
    const auto& decl = *scope.statements[start];
    if (decl.kind != S::Variable || decl.type != "string" || !decl.expression ||
        start + 1 == scope.statements.size()) return 0;
    const auto& init = *decl.expression;
    if (init.kind != K::Binary || init.binding != B::None || init.text != "+") return 0;

    if (!independent_of(init,decl.local_id) || !collect_concat_parts(init,parts)) return 0;
    std::size_t next = start + 1;
    for (; next < scope.statements.size(); ++next) {
        const auto& stmt = *scope.statements[next];
        if (stmt.kind != S::Expression || !stmt.expression) break;
        const auto& assignment = *stmt.expression;
        const auto* suffix = local_append_suffix(assignment);
        if (!suffix || assignment.args[0]->local_id != decl.local_id || !independent_of(*suffix,decl.local_id)) break;
        const auto prior = parts.size();
        if (!collect_concat_parts(*suffix,parts)) { parts.resize(prior); break; }
    }
    return next;
}

// Keep a separate, normally owned string outside each loop-local borrow.
// The input and escape proofs are the same as for the bounded stack view.
std::vector<const Expr*> Builder::prepare_join_caches(const Stmt& loop) {
    std::vector<const Expr*> borrows;
    if (!lower.core() || !lower.options.optimize_loops || lower.module.instrument_budget ||
        !loop.body || loop.body->kind != Stmt::Kind::Block) return borrows;
    const auto& scope = *loop.body;
    for (std::size_t i = 0; i < scope.statements.size() && joined_byte_borrows.size() + borrows.size() < 8; ++i) {
        std::vector<const Expr*> parts;
        const auto next = join_inputs(scope,i,parts);
        if (!next) continue;
        const auto* borrow = inline_byte_join(parts) ? nullptr : local_byte_borrow(scope,next,scope.statements[i]->local_id);
        if (borrow) {
            join_cache_slots[borrow] = temp("string");
            borrows.push_back(borrow);
        }
        i = next - 1;
    }
    return borrows;
}

std::size_t Builder::join_local_appends(const Stmt& scope,std::size_t start) {
    if (!lower.options.optimize_loops || lower.module.instrument_budget ||
        !(lower.core() || lower.options.standalone_executable)) return 0;
    const auto& decl = *scope.statements[start];
    std::vector<const Expr*> parts;
    const auto next = join_inputs(scope,start,parts);
    if (!next) return 0;
    // Bound frame storage per method. Hosted joins use the inline copies for up to eight parts.
    const bool bounded = (lower.core() || parts.size() <= 8) && joined_byte_borrows.size() < 8;
    const auto* borrow = bounded ? local_byte_borrow(scope,next,decl.local_id) : nullptr;
    if (next == start + 1 && !borrow) return 0;
    if (borrow) joined_byte_borrows.insert(borrow);
    locals[decl.local_id] = join_strings(parts,scope.statements[next - 1]->expression->token.at,borrow).value;
    return next - start;
}

void Builder::append_with_room(Reg dest,Reg suffix,Reg room_slot) {
    // The slow append clears the scalar-count cache before granting room. The
    // loop proof permits only appends, so no length lookup can refill it here.
    const auto tail = text_header(suffix);
    const auto bytes = load(Type::I64,offset(tail,offsetof(BrTextHeader,size)));
    const auto room = load(Type::I64,room_slot);
    const auto fast=block(), slow=block(), done=block();
    branch(instruction(Op::And,Type::I32,{cmp("ne",room,integer(Type::I64,0)),cmp("ule",bytes,room)}),fast,slow);
    current=fast;
    const auto header=load(Type::Ptr,dest);
    const auto size_slot=offset(header,offsetof(BrTextHeader,size));
    const auto used=load(Type::I64,size_slot);
    const auto data=load(Type::Ptr,offset(header,offsetof(BrTextHeader,data)));
    const auto target=instruction(Op::Offset,Type::Ptr,{data,used});
    const auto from=load(Type::Ptr,offset(tail,offsetof(BrTextHeader,data)));
    copy_frame_part(target,from,bytes);
    const auto total=instruction(Op::Add,Type::I64,{used,bytes});
    store(size_slot,total);
    store(instruction(Op::Offset,Type::Ptr,{data,total}),integer(Type::I8,0));
    store(room_slot,instruction(Op::Sub,Type::I64,{room,bytes}));
    jump(done);
    current=slow;
    store(room_slot,call("br_append_room",Type::I64,{context,site(),dest,suffix}));
    jump(done);
    current=done;
}

Value Builder::expression(const Expr& e){
    if (remainder_cursor && remainder_cursor->expression == &e) {
        const auto fraction = load(Type::I64,remainder_cursor->slot);
        const auto residue = instruction(Op::UMulHigh,Type::I64,{fraction,remainder_cursor->modulus});
        return {"int",cast(residue,Type::I32,"trunc")};
    }
    if(lower.options.edit_data && e.kind==K::RuntimeOperand) {
        auto& slot=lower.options.edit_data->slots.at(&e);
        slot.emitted=true;
        return from_memory(e.type,address(slot.symbol));
    }
    if (e.kind == K::Call && joined_byte_borrows.contains(&e)) {
        // The pointer is confined to scalar byte reads and the string is never
        // reassigned or shared, so the public data/length header suffices.
        const auto header = text_header(load(Type::Ptr,locals.at(e.args[1]->local_id)));
        store(reference(*e.args[2]),load(Type::I64,offset(header,offsetof(BrTextHeader,size))));
        return {"byte*",load(Type::Ptr,offset(header,offsetof(BrTextHeader,data)))};
    }
    if (e.kind == K::Call && !projected_calls.empty()) {
        if (auto it = projected_calls.find(&e); it != projected_calls.end())
            return projected_call(e,projected_lists.at(it->second));
    }
    if (!forwarded_utf8_reads.empty()) {
        if (auto it=forwarded_utf8_reads.find(&e); it!=forwarded_utf8_reads.end()) return {e.type,it->second};
    }
    if (&e == rotating_index.expression) {
        const auto previous = load(Type::I32,rotating_index.cursor);
        // previous < size and stride <= size, so this sum fits in uint32.
        const auto next = instruction(Op::Add,Type::I32,{previous,rotating_index.stride});
        const auto wrapped = instruction(Op::Sub,Type::I32,{next,rotating_index.size});
        store(rotating_index.cursor,instruction(Op::Select,Type::I32,
            {cmp("uge",next,rotating_index.size),wrapped,next}));
        return {"int",previous};
    }
    if (&e == stable_loop_limit) return {"int",stable_loop_value};
    if (e.kind == K::Postfix && affine_ops.contains(&e)) {
        const auto slot = locals.at(e.args[0]->local_id);
        const auto old = load(Type::I32,slot);
        store(slot,instruction(Op::Add,Type::I32,{old,integer(Type::I32,1)},0,"nsw"));
        return {"int",old};
    }
    at=e.token.at;
    if ((e.kind == K::Index || e.kind == K::Member) && !e.args.empty() &&
        e.args[0]->kind == K::Name && e.args[0]->binding == B::Local) {
        if (auto found = indexed_arrays.find(e.args[0]->local_id); found != indexed_arrays.end()) {
            const auto& array = found->second;
            if (e.kind == K::Member)
                return {"int", e.text == "Rank" ? integer(Type::I32, 1) : array.length};
            auto index = expression(*e.args[1]).value;
            at = e.token.at;
            guard(cmp("uge", index, array.length), "index out of range");
            return indexed_element(array, index);
        }
    }
    if(e.kind==K::SizeOf)return {"int",integer(Type::I32,std::stoull(e.resolved))};
    if(e.kind==K::OptionalHas){auto p=expression(*e.args[0]).value;return {"bool",load(Type::I8,p)};}
    if(e.kind==K::OptionalValue)return from_memory(e.type,reference(e));
    if(e.kind==K::Let){
        // SnapshotReceiver on IStringable converts a copy. For a standalone
        // image, select the concrete copy size before calling its formatter.
        // In particular, a reference to a base class may point at a subclass.
        const auto* source=lower.program.find_class(referred(e.args[0]->type));
        if(lower.core() && e.text.starts_with("@conversion_receiver") && e.declared_type=="System.IStringable" &&
           source && !source->is_interface && !source->is_native && e.type=="string"){
            const auto* iface=lower.program.find_class(e.declared_type);
            const auto* conversion=find_method(*iface,"@convert.string");
            if(conversion && e.args[1]->resolved==conversion->id){
                const auto id=find_method(*iface,"ToString")->id;
                const auto value=expression(*e.args[0]);
                const auto output=temp("string"),done=block();
                auto format=[&](const Class& actual){
                    const auto* cls=&actual;
                    while(cls && !method_by_id(*cls,conversion->id))cls=lower.program.find_class(cls->base);
                    const auto* method=cls?method_by_id(*cls,conversion->id):nullptr;
                    if(!method || method->default_owner==iface->name){
                        cls=&actual;
                        while(cls && !method_by_id(*cls,id))cls=lower.program.find_class(cls->base);
                        method=cls?method_by_id(*cls,id):nullptr;
                    }
                    if(!method || method->is_abstract){
                        call("br_fail",Type::Void,{context,site(),string("missing IStringable formatter")});
                        jump(done);return;
                    }
                    const auto copy=temp(actual.name);
                    copy_value(actual.name,copy,value.value);
                    auto formatted=invoke(*cls,*method,copy,{},0,false);
                    assign("string",output,formatted);
                    jump(done);
                };
                if(!source->is_struct && !source->is_sealed){
                    const auto dynamic_type=load(Type::Ptr,value.value);
                    for(const auto& cls:lower.program.classes){
                        if(cls.name==source->name || cls.is_abstract || cls.is_interface || !emitted_class(cls) ||
                           !cls.generic_parameters.empty() || !derives_from(lower.program,cls.name,source->name))continue;
                        const auto match=block(),next=block();
                        branch(cmp("eq",dynamic_type,type(cls.name)),match,next);current=match;
                        format(cls);current=next;
                    }
                }
                format(*source);current=done;return {"string",output};
            }
        }
        if(is_reference(e.declared_type))
            locals[e.local_id]=borrow(e.args[0]->type,referred(e.declared_type),reference(*e.args[0]));
        else {auto slot=temp(e.declared_type);assign(e.declared_type,slot,expression(*e.args[0]));locals[e.local_id]=slot;}
        auto result=expression(*e.args[1]);locals.erase(e.local_id);return result;
    }
    if (e.kind == K::Conditional) {
        auto condition = expression(*e.args[0]);
        const auto result = temp(e.type);
        const auto yes = block(), no = block(), done = block();
        branch(condition.value,yes,no);
        auto lower_arm = [&](Label label, const Expr& arm) {
            current = label;
            auto value = expression(arm);
            if (lower.options.optimize_loops && value.type == e.type && fresh_handle(arm))
                take_handle(result,value);
            else
                assign(e.type,result,value);
            jump(done);
        };
        lower_arm(yes,*e.args[1]);
        lower_arm(no,*e.args[2]);
        current = done;
        return from_memory(e.type,result);
    }
    if(e.kind==K::Default){auto p=temp(e.type);initialize(e.type,p);return from_memory(e.type,p);}
    if(e.kind==K::Literal){if(e.type=="null")return {"null",null()};auto v=literal_value(e);if(e.type=="string"){auto s=v.as_string();auto p=temp("string");call("br_string",Type::Void,{context,site(),p,string(s),integer(Type::I64,s.size())});return {e.type,p};}const auto& l=lower.layout(e.type);std::uint64_t bits=0;if(e.type=="bool")bits=v.as_bool()?1:0;else if(e.type=="float")bits=std::bit_cast<std::uint32_t>(std::get<float>(v.data));else if(e.type=="double")bits=std::bit_cast<std::uint64_t>(std::get<double>(v.data));else bits=is_unsigned(e.type)?std::stoull(v.to_string()):static_cast<std::uint64_t>(v.as_int());return {e.type,integer(l.ir,bits)};}
    if(e.binding==B::EnumValue){const auto* en=lower.program.find_enum(e.type);for(const auto& m:en->members)if(m.name==e.text){auto bits=is_unsigned(en->underlying)?std::stoull(m.value):static_cast<std::uint64_t>(std::stoll(m.value));return {e.type,integer(lower.layout(e.type).ir,bits)};}throw std::runtime_error("unknown enum value during lowering");}
    if(e.binding==B::Field){
        if(const auto* c=lower.program.find_class(e.owner);c&&c->is_native&&!native_abi::library_pair(*c)){
            const auto* f=find_field(*c,e.text);if(!f)throw Error(e.token.at,"unknown native property","BLT4001");
            Reg object=f->is_static?0:(e.kind==K::Member?receiver(e):self);
            return library_call(native_abi::library_property_key(*c,*f),f->type,object,{});
        }
    }
    if(e.binding==B::Property){
        if (e.text == "Length" && e.args.size() == 1 && e.args[0]->binding == B::Local) {
            const auto found = private_arrays.find(e.args[0]->local_id);
            if (found != private_arrays.end() && found->second.length)
                return converted({"ulong",found->second.length},"int");
        }
        if(e.owner=="String"&&e.text=="Empty")return {"string",temp("string")};
        if(e.owner=="string" && (e.text=="Length" || e.text=="Count"))
            return string_call("Length","int",{{"string",receiver(e)}});
        if(e.owner=="string" && e.text=="ByteLength") {
            const auto slot = receiver(e);
            return lower.options.optimize_loops ? byte_length(slot) : string_call("ByteLength","int",{{"string",slot}});
        }
        if(e.owner=="Arena"){auto p=receiver(e);at=e.token.at;auto property=e.text=="UsedBytes"?0:e.text=="CapacityBytes"?1:e.text=="PeakBytes"?2:3;return {"ulong",call("br_arena_stat",Type::I64,{context,site(),p,integer(Type::I32,property)})};}
        if(e.owner=="Math"){
            double value=e.text=="Pi"?3.141592653589793238462643383279502884:e.text=="E"?2.718281828459045235360287471352662498:6.283185307179586476925286766559005768;
            if(e.type=="float")return {e.type,integer(Type::F32,std::bit_cast<std::uint32_t>(static_cast<float>(value)))};
            return {e.type,integer(Type::F64,std::bit_cast<std::uint64_t>(value))};
        }
        if(is_numeric(e.owner)){
            auto value=numeric_limit_value(e.owner,e.text=="MaxValue");
            std::uint64_t bits=0;
            if(e.owner=="float")bits=std::bit_cast<std::uint32_t>(std::get<float>(value.data));
            else if(e.owner=="double")bits=std::bit_cast<std::uint64_t>(std::get<double>(value.data));
            else bits=is_unsigned(e.owner)?std::get<std::uint64_t>(value.data):static_cast<std::uint64_t>(value.as_int());
            return {e.type,integer(lower.layout(e.type).ir,bits)};
        }
        auto p=receiver(e);at=e.token.at;
        if(is_array(e.owner)&&e.text=="Rank")return {"int",integer(Type::I32,array_rank(e.owner))};
        if(is_array(e.owner)||collection_kind(e.owner)=="List") {
            const auto member=e.text=="Capacity"?offsetof(BrSequenceHeader,capacity):offsetof(BrSequenceHeader,count);
            return {"int",sequence_size(p,member,collection_kind(e.owner) == "List")};
        }
        return {"int",call(e.text=="Capacity"?"br_capacity":"br_count",Type::I32,{context,site(),type(e.owner),p})};
    }
    if(e.kind==K::Name||e.kind==K::Member)return from_memory(e.type,reference(e));
    if(e.kind==K::Call){auto v=call_expr(e);if(is_reference(e.declared_type))return from_memory(e.type,v.value);return v;}
    if(e.kind==K::Index){
        if (e.owner == "string") {
            auto value = expression(*e.args[0]);
            if (!cannot_change_string(*e.args[1])) value = snapshot(value);
            auto index = converted(expression(*e.args[1]), "int");
            at = e.token.at;
            auto ordinary = [&] {
                return string_call("At", "char", {value, index});
            };
            const auto& input = *e.args[0];
            auto it = text_views.find(input.local_id);
            if (lower.options.optimize_loops && !lower.module.instrument_budget &&
                e.args[1]->kind == K::Literal && is_integer(e.args[1]->type) &&
                literal_value(*e.args[1]).to_string() == "0") {
                // An ASCII byte at offset zero is the first Unicode scalar, even
                // when a string from native code has a malformed suffix.
                const auto header = text_header(load(Type::Ptr,value.value));
                const auto length = load(Type::I64,offset(header,offsetof(BrTextHeader,size)));
                const auto read = block(), ascii = block(), slow = block(), done = block();
                const auto result = temp("char",false);
                branch(cmp("ne",length,integer(Type::I64,0)),read,slow);
                current = read;
                const auto first = load(Type::I8,load(Type::Ptr,offset(header,offsetof(BrTextHeader,data))));
                branch(cmp("ult",first,integer(Type::I8,128)),ascii,slow);
                current = ascii; store(result,cast(first,Type::I32,"zext")); jump(done);
                current = slow; store(result,ordinary().value); jump(done);
                current = done; return {"char",load(Type::I32,result)};
            }
            if (input.kind != K::Name || input.binding != B::Local || it == text_views.end()) return ordinary();
            const auto view = it->second;
            const auto i = cast(index.value, Type::I64, "sext");
            if (in_range_text_reads.contains(&e)) {
                const auto bytes = instruction(Op::Mul,Type::I64,{i,integer(Type::I64,sizeof(char32_t))});
                return {"char",load(Type::I32,instruction(Op::Offset,Type::Ptr,{view.data,bytes}))};
            }
            const auto fast = block(), slow = block(), done = block();
            const auto result = temp("char", false);
            // A missing view has length zero. An invalid index takes the same
            // path as ordinary indexing and preserves its exact exception.
            branch(cmp("ult", i, view.count), fast, slow);
            current = fast;
            const auto bytes = instruction(Op::Mul, Type::I64, {i, integer(Type::I64, sizeof(char32_t))});
            const auto addr = instruction(Op::Offset, Type::Ptr, {view.data, bytes});
            store(result, load(Type::I32, addr)); jump(done);
            current = slow; store(result, ordinary().value); jump(done);
            current = done; return {"char", load(Type::I32, result)};
        }
        if (auto* fact = private_array(e); fact && fact->maximum) {
            const auto pointer = reference(e);
            const auto limit = std::uint64_t(*fact->maximum) + 1;
            return {e.type, instruction(Op::Load, Type::I32, {pointer}, limit)};
        }
        return from_memory(e.type,reference(e));
    }
    if(e.kind==K::Pack){for(const auto& a:e.args)(void)expression(*a);return {"void",0};}
    if(e.kind==K::Array){auto p=temp(e.type);
        if(array_rank(e.type)>1){auto dimensions=alloc(e.dimensions.size()*8,false);for(std::size_t d=0;d<e.dimensions.size();++d)store(offset(dimensions,d*8),integer(Type::I64,e.dimensions[d]));call("br_array_shape",Type::Void,{context,site(),type(e.type),p,dimensions,integer(Type::I64,e.dimensions.size()),integer(Type::I32,0)});}
        else call("br_array",Type::Void,{context,site(),type(e.type),p,integer(Type::I64,e.args.size()),integer(Type::I32,0)});
        auto t=element_type(e.type);for(std::size_t n=0;n<e.args.size();++n){auto v=converted(expression(*e.args[n]),t);auto dest=call("br_index",Type::Ptr,{context,site(),type(e.type),p,integer(Type::I64,n)});assign(t,dest,v);}return {e.type,p};}
    if(e.kind==K::New){if(e.arrow){if(array_rank(e.type)<=1)return new_vector(e);auto p=temp(e.type);
        if(array_rank(e.type)>1){auto dimensions=alloc(e.args.size()*8,false);for(std::size_t d=0;d<e.args.size();++d){auto n=expression(*e.args[d]);at=e.token.at;if(!is_unsigned(n.type))guard(cmp("slt",n.value,integer(lower.layout(n.type).ir,0)),"array dimensions must be non-negative");n=converted(std::move(n),"ulong");store(offset(dimensions,d*8),n.value);}at=e.token.at;call("br_array_shape",Type::Void,{context,site(),type(e.type),p,dimensions,integer(Type::I64,e.args.size()),integer(Type::I32,1)});}
        initialize_array_elements(e.type,p);return {e.type,p};}
        auto arena=e.arena?reference(*e.arena):Reg(0);
        auto t=element_type(e.type);auto* c=lower.program.find_class(t);
        auto allocate=[&](){at=e.token.at;return arena?call("br_arena_new",Type::Ptr,{context,site(),arena,type(t)}):call("br_new",Type::Ptr,{context,site(),type(t)});};
        auto cleanup_failed=[&](Reg p){
            if(arena && lower.core())call("br_arena_failed",Type::Void,{context,arena,type(t),p},false);
            else call("br_new_failed",Type::Void,{context,type(t),p},false);
        };
        if(c){
            const auto* constructor=e.resolved.empty()?nullptr:method_by_id(*c,e.resolved);
            std::vector<Reg> prepared;
            if(arena&&constructor)for(std::size_t n=0;n<constructor->parameters.size();++n){const auto& parameter=constructor->parameters[n];const auto& argument=*e.args[n];if(is_reference(parameter.type))prepared.push_back(reference(argument));else prepared.push_back(snapshot(converted(expression(argument),parameter.type)).value);}
            auto p=allocate();const auto outer=failure,bad=block(),done=block();failure=bad;
            if(!constructor)initialize(t,p);else invoke(*c,*constructor,p,e.args,0,false,arena?&prepared:nullptr);
            failure=outer;jump(done);current=bad;cleanup_failed(p);jump(outer);current=done;return {e.type,p};
        }
        Value v;if(!e.args.empty())v=converted(expression(*e.args[0]),t);auto p=allocate();
        if(lower.layout(t).aggregate && !e.args.empty()){
            const auto outer=failure,bad=block(),done=block();failure=bad;
            assign(t,p,v);failure=outer;jump(done);
            current=bad;cleanup_failed(p);jump(outer);current=done;
        }else if(!e.args.empty())assign(t,p,v);else initialize(t,p);
        return {e.type,p};}
    if(e.kind==K::Delete){auto v=expression(*e.args[0]);at=e.token.at;call("br_delete",Type::Void,{context,site(),v.value});return {"void",0};}
    if(e.binding==B::Operator){
        auto ptr=reference(*e.args[0]);auto old=snapshot(from_memory(e.type,ptr));std::vector<Value> args{old};
        if(e.args.size()==2)args.push_back(snapshot(expression(*e.args[1])));
        at=e.token.at;const auto& c=*lower.program.find_class(e.owner);auto result=invoke_operator(c,*method_by_id(c,e.resolved),std::move(args));
        assign(e.type,ptr,result);return e.kind==K::Postfix?old:result;
    }
    if(e.kind==K::Assign){const auto& a=*e.args[0];const auto& b=*e.args[1];
        if(e.text=="?" "?="){auto p=reference(a);auto old=from_memory(a.type,p);auto missing=block(),done=block();branch(is_optional(a.type)?cmp("eq",load(Type::I8,old.value),integer(Type::I8,0)):cmp("eq",old.value,null()),missing,done);current=missing;assign(e.type,p,expression(b));jump(done);current=done;return from_memory(e.type,p);}
        if(e.text=="="&&a.kind==K::Index&&collection_kind(a.owner)=="Dictionary"){auto obj=expression(*a.args[0]);auto key=snapshot(converted(expression(*a.args[1]),generic_args(a.owner)[0]));auto rhs=snapshot(converted(expression(b),e.type));at=e.token.at;call("br_collection",Type::Void,{context,site(),type(a.owner),obj.value,string("Set"),null(),memory(key),memory(rhs)});return rhs;}
        auto ptr=reference(a);
        if (memory_region && memory_region->write == &e) memory_region->written_address = ptr;
        const bool append_string = e.text == "+=" && a.type == "string";
        if (const auto* suffix = lower.options.optimize_loops ? local_append_suffix(e) : nullptr) {
            auto prefix = from_memory("string",ptr);
            // The suffix can call code that overwrites this local through a reference.
            if (!cannot_change_string(*suffix)) prefix = snapshot(prefix);
            auto tail = concat_operand(*suffix);
            at = append_string ? e.token.at : b.token.at;
            if (append_loop.assignment == &e && prefix.value == ptr)
                append_with_room(ptr,load(Type::Ptr,tail.value),append_loop.room);
            else
                call("br_concat",Type::Void,{context,site(),ptr,prefix.value,tail.value});
            return from_memory(e.type,ptr);
        }
        Value old;
        if (e.text != "=") {
            old = from_memory(a.type,ptr);
            // A formatter on a non-string RHS can run user code even when the
            // argument itself is a simple name.
            if (!append_string || b.type != "string" || !cannot_change_string(b))
                old = snapshot(old);
        }
        auto rhs=append_string && b.type=="string" ? concat_operand(b) : expression(b);at=e.token.at;
        if (bounded_additions.contains(&e)) {
            const auto gain = converted(std::move(rhs), e.type);
            rhs = {e.type, instruction(Op::Add, lower.layout(e.type).ir, {old.value, gain.value}, 0,
                                       e.type == "int" ? "nsw" : "")};
        } else if(e.text!="="){const auto op=e.text.substr(0,e.text.size()-1);rhs=(op=="&"||op=="|"||op=="^"||op=="<<"||op==">>")?bitwise(op,old,rhs,e.type):arithmetic(op,old,rhs,finite_operations.contains(&e));}
        // A newly allocated array is independent of the referenced destination.
        // Take checks the destination's arena and copies across regions.
        const bool fresh_array_for_ref = lower.options.optimize_loops && lower.core() &&
            e.text == "=" && a.binding == B::Local && is_reference(a.declared_type) &&
            b.kind == K::New && b.arrow && is_array(b.type) && a.type == b.type && fresh_handle(b);
        if ((append_string && a.binding == B::Local && !is_reference(a.declared_type)) || fresh_array_for_ref)
            take_handle(ptr,rhs);
        else assign(e.type,ptr,rhs);
        auto result=from_memory(e.type,ptr);
        if (memory_region && memory_region->write==&e) memory_region->written_byte=result.value;
        return result;}
    if(e.kind==K::Unary||e.kind==K::Postfix){const auto& a=*e.args[0];if(e.text=="&")return {e.type,reference(a)};if(e.text=="*")return from_memory(e.type,reference(e));
        if(e.text=="++"||e.text=="--"){
            auto ptr=reference(a);auto old=from_memory(a.type,ptr);
            auto one=converted({"int",integer(Type::I32,1)},promoted(a.type));
            const bool increment=e.text=="++";
            auto updated=bounded_additions.contains(&e)
                ? Value{"int",instruction(increment?Op::Add:Op::Sub,Type::I32,{old.value,one.value},0,"nsw")}
                : arithmetic(increment?"+":"-",old,one);
            at=e.token.at;updated=converted(updated,e.type);assign(e.type,ptr,updated);return e.kind==K::Postfix?old:updated;
        }
        auto v=expression(a);at=e.token.at;if(e.text=="!")return {"bool",boolean(cmp("eq",v.value,integer(fn.registers[v.value],0)))};v=converted(std::move(v),e.type);if(e.text=="+")return v;if(e.text=="~")return {e.type,instruction(Op::Xor,lower.layout(e.type).ir,{v.value,integer(lower.layout(e.type).ir,~std::uint64_t{0})})};
        if(is_floating(e.type))return {e.type,instruction(Op::FNeg,lower.layout(e.type).ir,{v.value})};
        return arithmetic("-",{e.type,integer(lower.layout(e.type).ir,0)},v);
    }
    if(e.kind==K::Binary){const auto& a=*e.args[0];const auto& b=*e.args[1];
        if(e.text=="??"&&is_optional(a.type)) {
            auto left=expression(a);auto result=temp(e.type);auto present=block(),missing=block(),done=block();
            branch(load(Type::I8,left.value),present,missing);current=present;
            assign(e.type,result,is_optional(e.type)?left:from_memory(element_type(a.type),offset(left.value,lower.layout(a.type).alignment)));jump(done);
            current=missing;assign(e.type,result,expression(b));jump(done);current=done;return from_memory(e.type,result);
        }
        if(e.text=="??"){
            auto left=expression(a);auto result=temp(e.type);assign(e.type,result,left);auto right=block(),done=block();branch(cmp("eq",left.value,null()),right,done);
            current=right;assign(e.type,result,expression(b));jump(done);current=done;return from_memory(e.type,result);
        }
        if(e.text=="&"||e.text=="|"||e.text=="^"||e.text=="<<"||e.text==">>"){auto left=snapshot(expression(a));auto right=expression(b);return bitwise(e.text,left,right,e.type);}
        if(e.text=="+"&&(a.type=="string"||b.type=="string")){
            if ((lower.core() || lower.options.standalone_executable) && lower.options.optimize_loops && !lower.module.instrument_budget &&
                (a.kind == K::Binary || b.kind == K::Binary)) {
                std::vector<const Expr*> parts;
                if (collect_concat_parts(e,parts) && parts.size() >= 3)
                    return join_strings(parts,e.token.at);
            }
            if (lower.options.optimize_loops && !lower.module.instrument_budget && lower.options.standalone_executable && !lower.core() &&
                a.kind == K::Binary && a.binding == B::None && a.text == "+" &&
                a.args[0]->type == "string" && a.args[1]->type == "string" && b.type == "string" &&
                cannot_change_string(*a.args[1]) && cannot_change_string(b)) {
                // Later reads cannot modify an earlier operand. Construct the
                // complete result once after evaluating all three in order.
                const auto first = concat_operand(*a.args[0]), middle = concat_operand(*a.args[1]), last = concat_operand(b);
                const auto result = temp("string");
                const auto parts=alloc(3*lower.layout("null").size,false);
                store(parts,load(Type::Ptr,first.value));
                store(offset(parts,lower.layout("null").size),load(Type::Ptr,middle.value));
                store(offset(parts,2*lower.layout("null").size),load(Type::Ptr,last.value));
                lower.hosted_text_call(*this,"Join",Type::Void,{result,parts,integer(Type::I64,3)},true);
                return {"string",result};
            }
            auto left=concat_operand(a);
            if (a.type == "string" && !fresh_handle(a) && (b.type != "string" || !cannot_change_string(b)))
                left=snapshot(left);
            auto right=concat_operand(b);
            if (lower.options.optimize_loops && a.kind == K::Binary && a.binding == B::None &&
                a.text == "+" && a.type == "string") {
                // A preceding string concatenation already produced a private
                // owning slot. Reuse it for the next pair of operands.
                call("br_concat",Type::Void,{context,site(),left.value,left.value,right.value});
                return left;
            }
            return arithmetic("+",std::move(left),std::move(right));
        }
        if(e.text==","){(void)expression(a);return expression(b);}
        if(e.text=="&&"||e.text=="||"){
            auto left=expression(a);
            if(lower.options.optimize_loops && simple_integer_test(a) && simple_integer_test(b)) {
                auto right=expression(b);
                return {"bool",instruction(e.text=="&&"?Op::And:Op::Or,Type::I8,{left.value,right.value})};
            }
            auto p=temp("bool",false);store(p,left.value);auto right=block(),done=block();
            if(e.text=="&&")branch(left.value,right,done);else branch(left.value,done,right);
            current=right;auto v=expression(b);store(p,v.value);jump(done);current=done;return from_memory("bool",p);
        }
        // Reading two local slots and comparing scalar elements cannot run user
        // code. A value snapshot would allocate and copy both entire sequences.
        bool borrow_sequences = false;
        if (lower.options.optimize_loops && (e.text == "==" || e.text == "!=") &&
            a.kind == K::Name && a.binding == B::Local && b.kind == K::Name && b.binding == B::Local &&
            a.type == b.type) {
            if (is_array(a.type) && is_integer(element_type(a.type))) {
                const auto x = private_arrays.find(a.local_id), y = private_arrays.find(b.local_id);
                if (x != private_arrays.end() && y != private_arrays.end() &&
                    x->second.length && y->second.length && x->second.data && y->second.data) {
                    const auto result = temp("bool",false);
                    store(result,integer(Type::I8,0));
                    const auto compare = block(), done = block();
                    branch(cmp("eq",x->second.length,y->second.length),compare,done);
                    current = compare;
                    const auto size = integer(Type::I64,lower.layout(element_type(a.type)).size);
                    const auto bytes = instruction(Op::Mul,Type::I64,{x->second.length,size});
                    // Fresh integer storage starts at zero. A confined array whose
                    // largest possible element is still zero needs no payload reads.
                    const bool left_zero = x->second.confined_elements && x->second.maximum == 0;
                    const bool right_zero = y->second.confined_elements && y->second.maximum == 0;
                    const auto left = x->second.data, right = y->second.data;
                    const auto equal_bytes = left_zero && right_zero ? integer(Type::I8,1) :
                        left_zero ? bytes_equal(right,left,bytes,true) : bytes_equal(left,right,bytes,right_zero);
                    store(result,equal_bytes);
                    jump(done);
                    current = done;
                    const auto equal = load(Type::I8,result);
                    return {"bool",e.text == "==" ? equal : instruction(Op::Xor,Type::I8,{equal,integer(Type::I8,1)})};
                }
            }
            if (is_array(a.type))
                borrow_sequences = native_abi::scalar_storage_kind(lower.layout(element_type(a.type)).kind);
            else if (collection_kind(a.type) == "List")
                borrow_sequences = native_abi::scalar_storage_kind(lower.layout(generic_args(a.type).at(0)).kind);
        }
        auto left = expression(a);
        if (!borrow_sequences && (left.type != "string" || !cannot_change_string(b))) left = snapshot(left);
        auto right = expression(b);
        if (!borrow_sequences && right.type != "string") right = snapshot(right);
        at = e.token.at;
        bool compare=e.text=="=="||e.text=="!="||e.text=="<"||e.text=="<="||e.text==">"||e.text==">=";
        if(compare && is_pointer(left.type) && is_pointer(right.type) && left.type!=right.type) {
            if (is_interface(lower.program,element_type(left.type))) right=converted(std::move(right),left.type);
            else if (is_interface(lower.program,element_type(right.type))) left=converted(std::move(left),right.type);
        }
        if(compare&&((is_optional(left.type)&&right.type=="null")||(is_optional(right.type)&&left.type=="null"))) {
            const auto optional=is_optional(left.type)?left:right;
            return {"bool",boolean(cmp(e.text=="=="?"eq":"ne",load(Type::I8,optional.value),integer(Type::I8,0)))};
        }
        if (left.type == "string" && right.type == "string" &&
            (e.text == "==" || e.text == "!=")) {
            const auto same = string_equal(left.value,right.value);
            return {"bool", e.text == "==" ? same : instruction(Op::Xor,Type::I8,{same,integer(Type::I8,1)})};
        }
        if (compare && left.type=="string" && right.type=="string") {
            const auto order = string_call("Compare","int",{left,right}).value;
            const auto predicate = e.text=="<" ? "slt" : e.text=="<=" ? "sle" : e.text==">" ? "sgt" : "sge";
            return {"bool",boolean(cmp(predicate,order,integer(Type::I32,0)))};
        }
        if(compare){auto common=common_numeric(left.type,right.type);if(!common.empty()){left=converted(std::move(left),common);right=converted(std::move(right),common);}else if(is_pointer(left.type)&&right.type=="null")right=converted(std::move(right),left.type);else if(left.type=="null"&&is_pointer(right.type))left=converted(std::move(left),right.type);
            const auto& layout=lower.layout(left.type);Reg result=0;
            if(layout.aggregate){int op=e.text=="=="?0:e.text=="!="?1:e.text=="<"?2:e.text=="<="?3:e.text==">"?4:5;result=call("br_compare",Type::I32,{context,site(),type(left.type),left.value,right.value,integer(Type::I32,static_cast<std::uint64_t>(op))});}
            else {std::string pred=e.text=="=="?"eq":e.text=="!="?"ne":e.text=="<"?"lt":e.text=="<="?"le":e.text==">"?"gt":"ge";if(layout.kind==native_abi::Float)pred=e.text=="!="?"une":"o"+pred;else if(e.text!="=="&&e.text!="!=")pred=(layout.kind==native_abi::Signed?"s":"u")+pred;result=cmp(pred,left.value,right.value);}return {"bool",boolean(result)};
        }
        if (affine_ops.contains(&e))
            return {"int",instruction(e.text=="+"?Op::Add:e.text=="-"?Op::Sub:Op::Mul,
                                      Type::I32,{left.value,right.value})};
        return arithmetic(e.text,left,right,finite_operations.contains(&e));
    }
    throw Error(e.token.at,"native backend does not recognize this analyzed expression","BLT4001");
}

} // namespace bolt::ir::lowering
