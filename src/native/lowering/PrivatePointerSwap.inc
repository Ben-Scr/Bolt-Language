// Track two private scalar values in pointer order. Exchanging the values lets
// LLVM keep subsequent dereferences in registers. A single bit records which
// original local each value belongs to for later direct reads.
static bool promote_scalar_swap(Builder& b, const Builder::ConditionalSwap& swap) {
    auto& fn = b.fn;
    const Label exchange = fn.blocks[swap.header].code.back().yes;
    std::array<Reg,2> slots{swap.first, swap.second}, cells{};
    std::unordered_map<Reg,std::size_t> allocations;
    for (const auto& i : b.prologue)
        if (i.op == Op::Alloca) allocations.emplace(i.result, i.immediate);
    for (const auto& i : fn.blocks.front().code) {
        if (i.op != Op::Store) continue;
        for (std::size_t n = 0; n < slots.size(); ++n) {
            if (i.args[0] != slots[n]) continue;
            if (cells[n] || !allocations.contains(i.args[1])) return false;
            cells[n] = i.args[1];
        }
    }
    if (!cells[0] || !cells[1] || cells[0] == cells[1]) return false;
    for (const auto cell : cells)
        if (cell == slots[0] || cell == slots[1]) return false;

    struct PointerRead { Reg cell; Label block; };
    std::unordered_map<Reg,PointerRead> reads;
    std::unordered_set<Reg> nulls;
    // A chain with a single predecessor keeps a loaded pointer valid across
    // the null/overflow guard blocks within an expression.
    const auto multiple = static_cast<Label>(fn.blocks.size());
    std::vector<std::optional<Label>> predecessor(fn.blocks.size());
    auto edge = [&](Label from, Label to) {
        auto& pred = predecessor[to];
        pred = pred ? multiple : from;
    };
    for (Label block = 0; block < fn.blocks.size(); ++block) {
        if (block == exchange) continue;
        for (const auto& i : fn.blocks[block].code) {
            if (i.op == Op::Jump || i.op == Op::Branch) edge(block, i.yes);
            if (i.op == Op::Branch) edge(block, i.no);
            if (i.op == Op::Constant && !i.immediate && fn.registers[i.result] == Type::Ptr) nulls.insert(i.result);
            for (std::size_t n = 0; n < slots.size(); ++n) {
                if (i.args.empty() || i.args[0] != slots[n]) continue;
                if (block && i.op == Op::Load && fn.registers[i.result] == Type::Ptr)
                    reads.emplace(i.result, PointerRead{cells[n],block});
                else if (block || i.op != Op::Store || i.args[1] != cells[n]) return false;
            }
        }
    }
    if (predecessor[0]) return false;
    auto unexchanged = [&](Label from, Label to) {
        for (auto steps = fn.blocks.size(); from != to; --steps) {
            if (!steps || !predecessor[to]) return false;
            to = *predecessor[to];
            if (to == multiple || to == swap.header) return false;
        }
        return true;
    };
    Type scalar = Type::Void;
    for (Label block = 0; block < fn.blocks.size(); ++block) {
        if (block == exchange) continue;
        for (const auto& i : fn.blocks[block].code) for (std::size_t n = 0; n < i.args.size(); ++n) {
            const auto arg = i.args[n];
            const bool direct = arg == cells[0] || arg == cells[1];
            const auto read = reads.find(arg);
            if (!direct && read == reads.end()) continue;
            if (direct && !block && i.op == Op::Store && n == 1 &&
                ((i.args[0] == slots[0] && arg == cells[0]) || (i.args[0] == slots[1] && arg == cells[1]))) continue;
            if (!direct && i.op == Op::Compare && (i.text == "eq" || i.text == "ne") && nulls.contains(i.args[1-n])) continue;
            if (n || (i.op != Op::Load && i.op != Op::Store) || (direct && block && i.op == Op::Store)) return false;
            if (!direct && !unexchanged(read->second.block,block)) return false;
            const auto type = fn.registers[i.op == Op::Load ? i.result : i.args[1]];
            if (type == Type::Ptr || (scalar != Type::Void && type != scalar)) return false;
            scalar = type;
        }
    }
    if (scalar == Type::Void || allocations.at(cells[0]) != width(scalar) ||
        allocations.at(cells[1]) != width(scalar)) return false;

    const Reg flipped = b.alloc(1);
    for (Label block = 1; block < fn.blocks.size(); ++block) {
        if (block == exchange) continue;
        auto original = std::move(fn.blocks[block].code);
        b.current = block;
        for (auto& i : original) {
            if (i.op == Op::Load || i.op == Op::Store) {
                const Reg addr = i.args[0];
                if (auto read = reads.find(addr); read != reads.end()) i.args[0] = read->second.cell;
                else if (addr == cells[0] || addr == cells[1]) {
                    const Reg other = addr == cells[0] ? cells[1] : cells[0];
                    i.op = Op::Select;
                    i.args = {b.load(Type::I8,flipped), b.load(scalar,other), b.load(scalar,addr)};
                    i.text.clear();
                    i.immediate = 0;
                }
            }
            fn.blocks[block].code.push_back(std::move(i));
        }
    }
    b.current = swap.header;
    fn.blocks[b.current].code.pop_back();
    const Reg x = b.load(scalar,cells[0]), y = b.load(scalar,cells[1]);
    b.store(cells[0], b.instruction(Op::Select,scalar,{swap.condition,y,x}));
    b.store(cells[1], b.instruction(Op::Select,scalar,{swap.condition,x,y}));
    const Reg changed = b.boolean(b.cmp("ne",swap.condition,b.integer(fn.registers[swap.condition],0)));
    b.store(flipped,b.instruction(Op::Xor,Type::I8,{b.load(Type::I8,flipped),changed}));
    b.jump(swap.done);
    return true;
}
