// Sum signed int elements into independent long locals. Once length and
// accumulator headroom are proven, the loop has no exceptional exits and
// LLVM can vectorize the widening reductions.
bool Builder::widening_sequence_sum(const Stmt& loop, const Expr& limit) {
    using S = Stmt::Kind;
    const auto* first = loop.init->expression.get();
    if (!first || first->type != "int" || !pure_scalar_value(*first) ||
        !independent_of(*first,loop.init->local_id) || limit.type != "int") return false;

    struct Sum { Reg result; const Expr* source; Reg data = 0; };
    std::vector<Sum> sums;
    auto inspect = [&](const Stmt& st) {
        const auto* op = st.expression.get();
        if (st.kind != S::Expression || !op || op->kind != K::Assign || op->binding != B::None ||
            op->text != "+=" || op->args.size() != 2) return false;
        const auto& dest = *op->args[0];
        if (dest.kind != K::Name || dest.binding != B::Local || dest.type != "long" ||
            is_reference(dest.declared_type)) return false;
        const auto& value = *op->args[1];
        const auto* access = &value;
        if (value.kind == K::Call && value.binding == B::Cast && value.type == "long" && value.args.size() == 2)
            access = value.args[1].get();
        if (access->type != "int" || access->args.size() != 2) return false;
        const auto& index = *access->args[1];
        if (index.kind != K::Name || index.binding != B::Local || index.local_id != loop.init->local_id) return false;
        const Expr* source = access->args[0].get();
        if (access->kind == K::Call) {
            if (access->binding != B::Method || access->is_extension || source->kind != K::Member ||
                source->arrow || source->text != "@get.@indexer" || source->args.size() != 1 ||
                access->owner != "System.Collections.Generic.List<int>") return false;
            const auto* cls = lower.program.find_class(access->owner);
            if (!cls || cls->token.at.file != "<bolt-stdlib>/System/Collections/Generic/List.bolt") return false;
            source = source->args[0].get();
        } else if (access->kind != K::Index || access->binding != B::None ||
                   (source->type != "int[]" && source->type != "Bolt.Runtime.Buffer<int>")) return false;
        if (source->kind != K::Name || source->binding != B::Local || is_reference(source->declared_type) ||
            projected_lists.contains(source->local_id) || indexed_arrays.contains(source->local_id)) return false;
        const auto slot = locals.at(dest.local_id);
        if (std::any_of(sums.begin(),sums.end(),[&](const Sum& s){return s.result == slot;})) return false;
        sums.push_back({slot,source});
        return true;
    };
    if (loop.body->kind == S::Block) {
        for (const auto& st : loop.body->statements) if (!inspect(*st)) return false;
    } else if (!inspect(*loop.body)) return false;
    if (sums.empty()) return false;
    const bool scalar_limit = limit.kind == K::Literal || (limit.kind == K::Name &&
        limit.binding == B::Local && !is_reference(limit.declared_type) && limit.local_id != loop.init->local_id);
    // Only the built-in length of a local being scanned can serve as a member
    // bound. Each accepted body statement reads an int and writes a long local;
    // it cannot resize the collection or call user code between iterations.
    if (!scalar_limit) {
        const Expr* owner = nullptr;
        if (limit.kind == K::Member && limit.binding == B::Property && !limit.arrow && limit.args.size() == 1 &&
            (limit.owner == "int[]" || limit.owner == "Bolt.Runtime.Buffer<int>") &&
            (limit.text == "Length" || limit.text == "Count")) owner = limit.args[0].get();
        if (limit.kind == K::Call && limit.binding == B::Method && !limit.is_extension &&
            limit.owner == "System.Collections.Generic.List<int>" && limit.args.size() == 1) {
            const auto& member = *limit.args[0];
            if (member.kind == K::Member && !member.arrow && member.args.size() == 1 &&
                (member.text == "@get.Count" || member.text == "@get.Length")) owner = member.args[0].get();
        }
        if (!owner || owner->kind != K::Name || owner->binding != B::Local ||
            std::none_of(sums.begin(),sums.end(),[&](const Sum& sum) { return sum.source->local_id == owner->local_id; }))
            return false;
    }

    const auto fallback = block(), done = block(), positive = block();
    auto require = [&](Reg condition) {
        const auto next = block();
        branch(condition,next,fallback);
        current = next;
    };
    const auto begin = expression(*first).value;
    const auto stop = expression(limit).value;
    branch(cmp("slt",begin,stop),positive,done);
    current = positive;
    // A negative start, a short source or insufficient headroom replays the
    // original checked loop before committing any observable accumulator.
    require(cmp("sge",begin,integer(Type::I32,0)));
    const auto start = cast(begin,Type::I64,"zext"), stop64 = cast(stop,Type::I64,"zext");
    const auto length = instruction(Op::Sub,Type::I64,{stop64,start});
    // Every possible prefix lies between initial - n*2^31 and
    // initial + n*(2^31-1). These headroom thresholds themselves fit i64.
    const auto low = instruction(Op::Add,Type::I64,{integer(Type::I64,UINT64_C(1)<<63),
        instruction(Op::Shl,Type::I64,{length,integer(Type::I64,31)})});
    const auto high = instruction(Op::Sub,Type::I64,{integer(Type::I64,INT64_MAX),
        instruction(Op::Mul,Type::I64,{length,integer(Type::I64,INT32_MAX)})});
    for (auto& sum : sums) {
        const auto& source = *sum.source;
        auto slot = locals.at(source.local_id);
        if (source.type == "System.Collections.Generic.List<int>") slot = lower.field(*this,source.type,"storage",slot);
        const auto header = load(Type::Ptr,slot);
        require(cmp("ne",header,null()));
        require(cmp("ule",stop64,load(Type::I64,offset(header,offsetof(BrSequenceHeader,count)))));
        sum.data = load_sequence_data(header);
        const auto initial = load(Type::I64,sum.result);
        require(cmp("sge",initial,low));
        require(cmp("sle",initial,high));
    }
    // Long ranges first try the runtime-selected kernel. It either adds every
    // element of each source or consumes nothing, leaving the scan below.
    const auto* runtime = lower.program.find_class("Bolt.Runtime.SequenceSearch");
    const auto* kernel = runtime ? find_method(*runtime,"SumInt32") : nullptr;
    if (kernel && kernel->analyzed) {
        const auto wide = block(), narrow = block();
        branch(cmp("uge",length,integer(Type::I64,64)),wide,narrow);
        current = wide;
        const auto offset_bytes = instruction(Op::Mul,Type::I64,{start,integer(Type::I64,4)});
        Reg consumed = 0;
        for (const auto& sum : sums) {
            const auto total = alloc(8,false);
            store(total,integer(Type::I64,0));
            const auto from = instruction(Op::Offset,Type::Ptr,{sum.data,offset_bytes});
            consumed = call(method_symbol(*runtime,*kernel),Type::I64,{context,from,length,total},false,false);
            store(sum.result,instruction(Op::Add,Type::I64,
                {load(Type::I64,sum.result),load(Type::I64,total)},0,"nsw"));
        }
        branch(cmp("eq",consumed,length),done,narrow);
        current = narrow;
    }
    const auto cursor = alloc(8), scan = block();
    store(cursor,start);
    jump(scan);
    current = scan;
    const auto i = load(Type::I64,cursor);
    const auto bytes = instruction(Op::Mul,Type::I64,{i,integer(Type::I64,4)});
    for (const auto& sum : sums) {
        const auto value = load(Type::I32,instruction(Op::Offset,Type::Ptr,{sum.data,bytes}));
        store(sum.result,instruction(Op::Add,Type::I64,
            {load(Type::I64,sum.result),cast(value,Type::I64,"sext")},0,"nsw"));
    }
    const auto next = instruction(Op::Add,Type::I64,{i,integer(Type::I64,1)});
    store(cursor,next);
    branch(cmp("ne",next,stop64),scan,done,4);
    current = fallback;
    ordinary_for(loop);
    jump(done);
    current = done;
    return true;
}
