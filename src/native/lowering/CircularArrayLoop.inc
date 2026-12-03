// Split a zero-based traversal at the wrap of (i + phase) & mask. Within
// each piece source and destination addresses advance linearly. On a short
// array or a possible checked overflow, use the ordinary loop from its start.
static bool linearize_wrapped_index(Builder& b, const Stmt& loop, const Expr& limit) {
    using S = Stmt::Kind;
    if (limit.kind != K::Literal || limit.type != "int" || !loop.init->expression ||
        loop.init->expression->kind != K::Literal || loop.init->expression->type != "int" ||
        literal_value(*loop.init->expression).as_int() != 0 ||
        loop.body->kind != S::Block || b.stable_loop_limit || !b.affine_data.empty()) return false;
    const auto& body = loop.body->statements;
    // The fallback and two linear pieces duplicate the body. Limit its code size.
    if (body.size() < 2 || body.size() > 5 || body[0]->kind != S::Variable || body[0]->type != "int" || !body[0]->expression) return false;
    const auto& wrap = *body[0]->expression;
    if (wrap.kind != K::Binary || wrap.binding != B::None || wrap.text != "&" || wrap.type != "int" ||
        wrap.args.size() != 2 || wrap.args[1]->kind != K::Literal || wrap.args[1]->type != "int") return false;
    const auto mask = literal_value(*wrap.args[1]).as_int(), n = literal_value(limit).as_int();
    if (mask < 1 || mask >= INT32_MAX || (mask & (mask+1)) || n < 8 || n > mask+1) return false;
    const auto& add = *wrap.args[0];
    const auto i = loop.init->local_id, k = body[0]->local_id;
    if (add.kind != K::Binary || add.binding != B::None || add.type != "int" || add.text != "+" || add.args.size() != 2) return false;
    const auto side = named_local(*add.args[0],i) ? 0u : 1u;
    const auto& phase = *add.args[1-side];
    if (!named_local(*add.args[side],i) || phase.kind != K::Name || phase.binding != B::Local || phase.type != "int" ||
        phase.local_id == i || is_reference(phase.declared_type)) return false;
    std::unordered_map<const Expr*,Reg> accesses;
    std::map<Reg,std::int64_t> lengths;
    bool wrapped_read = false;
    auto valid = [&](auto&& self, const Expr& e, bool destination) -> bool {
        if (e.kind == K::Index && e.binding == B::None) {
            auto* view = b.private_array(e);
            if (!view || view->nullable || !view->data || !view->length ||
                (!is_numeric(e.type) && !b.lower.layout(e.type).plain_struct)) return false;
            const auto& key = *e.args[1];
            if (!named_local(key,i) && !named_local(key,k)) return false;
            wrapped_read |= !destination && named_local(key,k);
            accesses.emplace(&e,view->data);
            auto& needed = lengths[view->length];
            needed = std::max<std::int64_t>(needed,named_local(key,k) ? mask+1 : n);
            return true;
        }
        if (e.kind == K::Member && e.binding == B::Field && !e.arrow && !e.is_static &&
            e.args.size() == 1 && b.lower.layout(e.owner).plain_struct)
            return self(self,*e.args[0],destination);
        if (destination || !is_numeric(e.type)) return false;
        if (e.kind == K::Literal) return true;
        if (e.kind == K::Name) return e.binding == B::Local && !is_reference(e.declared_type);
        return e.kind == K::Binary && e.binding == B::None && e.args.size() == 2 &&
            (e.text == "+" || e.text == "-" || e.text == "*" || e.text == "^" || e.text == "&" || e.text == "|") &&
            self(self,*e.args[0],false) && self(self,*e.args[1],false);
    };
    for (std::size_t j=1; j<body.size(); ++j) {
        const auto* e = body[j]->expression.get();
        if (body[j]->kind != S::Expression || !e || e->kind != K::Assign || e->binding != B::None ||
            e->text != "=" || e->args.size() != 2 || !valid(valid,*e->args[0],true) || !valid(valid,*e->args[1],false)) return false;
        if (e->args[0]->type != e->args[1]->type &&
            (!is_numeric(e->args[0]->type) || !is_numeric(e->args[1]->type))) return false;
    }
    if (!wrapped_read) return false;

    const auto slow = b.block(), fast = b.block(), done = b.block();
    const auto bias = b.expression(phase).value;
    auto safe = b.cmp("sle",bias,b.integer(Type::I32,INT32_MAX-(n-1)));
    for (auto [length,needed] : lengths)
        safe = b.instruction(Op::And,Type::I32,{safe,b.cmp("uge",length,b.integer(Type::I64,needed))});
    b.branch(safe,fast,slow);
    b.current = slow;
    b.ordinary_for(loop);
    b.jump(done);
    b.current = fast;
    b.statement(*loop.init);
    const auto slot = b.locals.at(i);
    const auto start = b.instruction(Op::And,Type::I32,{bias,b.integer(Type::I32,mask)});
    const auto remaining = b.instruction(Op::Sub,Type::I32,{b.integer(Type::I32,mask+1),start});
    const auto stop = b.integer(Type::I32,n);
    const auto first = b.instruction(Op::Select,Type::I32,{b.cmp("ult",remaining,stop),remaining,stop});
    b.affine_data = std::move(accesses);
    auto piece = [&](Reg end, Reg offset) {
        const auto body_label=b.block(), finish=b.block();
        b.jump(body_label);
        b.current=body_label;
        const auto pos=b.load(Type::I32,slot);
        // Preserve the usual lexical scope and lifetime of body temporaries.
        b.stable_loop_limit = &wrap;
        b.stable_loop_value = b.instruction(Op::Add,Type::I32,{pos,offset});
        b.statement(*loop.body);
        b.stable_loop_limit = nullptr;
        const auto next=b.instruction(Op::Add,Type::I32,{pos,b.integer(Type::I32,1)});
        b.store(slot,next);
        b.branch(b.cmp("ult",next,end),body_label,finish);
        b.current=finish;
    };
    piece(first,start);
    const auto tail=b.block();
    b.branch(b.cmp("ult",first,stop),tail,done);
    b.current=tail;
    piece(stop,b.instruction(Op::Sub,Type::I32,{b.integer(Type::I32,0),first}));
    b.affine_data.clear();
    b.jump(done);
    b.current=done;
    return true;
}
