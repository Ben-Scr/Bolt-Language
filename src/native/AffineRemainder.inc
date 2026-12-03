// Strength-reduce a dynamic remainder of an affine counted-loop index. The
// consumer can branch on the residue, index storage, or use ordinary arithmetic.
bool Builder::affine_remainder_loop(const Stmt& loop,const Expr& limit) {
    using S = Stmt::Kind;
    const auto counter = loop.init->local_id;
    const auto int_literal = [](const Expr& e) { return e.kind == K::Literal && e.type == "int"; };
    const auto local = [](const Expr& e) {
        return e.kind == K::Name && e.binding == B::Local && e.type == "int" && !is_reference(e.declared_type);
    };
    if (remainder_cursor || !loop.init->expression || !int_literal(*loop.init->expression) ||
        literal_value(*loop.init->expression).as_int() != 0 || (!local(limit) && !int_literal(limit))) return false;

    std::set<std::size_t> changed;
    std::vector<const Expr*> remainders;
    unsigned size = 0;
    auto visit_expr = [&](auto&& visit,const Expr& e) -> void {
        ++size;
        if (e.kind == K::Binary && e.binding == B::None && e.text == "%" && e.type == "int" &&
            e.args.size() == 2 && local(*e.args[1])) remainders.push_back(&e);
        if ((e.kind == K::Assign || e.kind == K::Postfix || e.kind == K::Unary) &&
            !e.args.empty() && (e.kind == K::Assign || e.text == "++" || e.text == "--") &&
            e.args[0]->binding == B::Local) changed.insert(e.args[0]->local_id);
        for (const auto& a : e.args) visit(visit,*a);
    };
    auto visit_stmt = [&](auto&& visit,const Stmt& s) -> bool {
        if (s.kind != S::Block && s.kind != S::Declarations && s.kind != S::Variable &&
            s.kind != S::Expression && s.kind != S::If && s.kind != S::Continue && s.kind != S::Break) return false;
        if (s.kind == S::Variable) changed.insert(s.local_id);
        for (auto e : {s.expression.get(),s.condition.get()}) if (e) visit_expr(visit_expr,*e);
        for (auto child : {s.body.get(),s.alternative.get()}) if (child && !visit(visit,*child)) return false;
        for (const auto& child : s.statements) if (!visit(visit,*child)) return false;
        return size <= 64;
    };
    // Unknown writes or a counter modified in the body invalidate the induction.
    if (!visit_stmt(visit_stmt,*loop.body) || changed.contains(counter) || remainders.empty() ||
        !lower.read_only.reads_only(*loop.body)) return false;
    changed.insert(counter);
    auto stable = [&](const Expr& e) { return int_literal(e) || (local(e) && !changed.contains(e.local_id)); };
    if (!stable(limit)) return false;
    for (const auto* rem : remainders) {
        const auto& divisor = *rem->args[1];
        if (!stable(divisor)) continue;
        const auto* varying = rem->args[0].get();
        const Expr* base = nullptr;
        if (varying->kind == K::Binary && varying->binding == B::None && varying->text == "+" &&
            varying->type == "int" && varying->args.size() == 2) {
            const auto side = stable(*varying->args[0]) ? 0u : 1u;
            base = varying->args[side].get();
            if (!stable(*base)) continue;
            varying = varying->args[1-side].get();
        }
        std::int64_t scale = 1;
        if (varying->kind == K::Binary && varying->binding == B::None && varying->text == "*" &&
            varying->type == "int" && varying->args.size() == 2) {
            const auto side = int_literal(*varying->args[0]) ? 0u : 1u;
            if (!int_literal(*varying->args[side])) continue;
            scale = literal_value(*varying->args[side]).as_int();
            varying = varying->args[1-side].get();
        }
        if (!named_local(*varying,counter) || scale < 1) continue;
        const auto trips = expression(limit).value, modulus = expression(divisor).value;
        const auto start = base ? expression(*base).value : integer(Type::I32,0);
        const auto last = instruction(Op::Sub,Type::I64,{cast(trips,Type::I64,"sext"),integer(Type::I64,1)});
        const auto product = instruction(Op::Mul,Type::I64,{last,integer(Type::I64,scale)});
        const auto maximum = instruction(Op::Add,Type::I64,{product,cast(start,Type::I64,"sext")});
        const auto profitable = cmp("sge",trips,integer(Type::I32,16));
        const auto positive = cmp("sgt",modulus,integer(Type::I32,0));
        const auto safe = instruction(Op::And,Type::I32,{cmp("sge",start,integer(Type::I32,0)),
                                                         cmp("sle",maximum,integer(Type::I64,INT32_MAX))});
        const auto fast = block(), checked = block(), done = block();
        branch(instruction(Op::And,Type::I32,{instruction(Op::And,Type::I32,{profitable,positive}),safe}),fast,checked);
        current = fast;
        // Let M=ceil(2^64/d). For a nonnegative int n, the high half of
        // (low64(n*M) * d) is n % d: n*(M*d-2^64) is below 2^64.
        // Advance the low product by addition, independently of its consumer.
        // At d=1 the multiplier wraps to zero and every residue is zero.
        const auto d = cast(modulus,Type::I64,"zext");
        const auto reciprocal = instruction(Op::Add,Type::I64,{
            instruction(Op::UDiv,Type::I64,{integer(Type::I64,UINT64_MAX),d}),integer(Type::I64,1)});
        const auto slot = alloc(8);
        store(slot,instruction(Op::Mul,Type::I64,{cast(start,Type::I64,"zext"),reciprocal}));
        const auto stride = instruction(Op::Mul,Type::I64,{integer(Type::I64,scale),reciprocal});
        remainder_cursor = RemainderCursor{rem,slot,stride,d};
        ordinary_for(loop,1);
        remainder_cursor.reset();
        jump(done);
        current = checked;
        ordinary_for(loop);
        jump(done);
        current = done;
        return true;
    }
    return false;
}
