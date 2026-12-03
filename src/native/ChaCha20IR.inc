// Each vector holds one RFC 8439 word from 8 or 16 independent blocks.
// All 16 state words stay in SSA registers across the ten double rounds.
static void emit_chacha20_kernel(std::ostream& out, int lanes) {
    using std::string;
    using std::to_string;
    const auto type = "<" + to_string(lanes) + " x i32>";
    auto vector_constant = [&](auto value) {
        string result = "<";
        for (int i = 0; i < lanes; ++i) {
            if (i) result += ", ";
            result += "i32 " + to_string(value(i));
        }
        return result + ">";
    };
    auto splat = [&](const string& value, const string& dest) {
        out << "  " << dest << ".one = insertelement " << type << " poison, i32 " << value << ", i32 0\n"
            << "  " << dest << " = shufflevector " << type << " " << dest << ".one, " << type
            << " poison, " << type << " zeroinitializer\n";
    };
    const auto symbol = "@bolt.chacha20.x" + to_string(lanes);
    const auto rotate = "@llvm.fshl.v" + to_string(lanes) + "i32";
    out << "declare " << type << " " << rotate << "(" << type << ", " << type << ", " << type << ")\n"
        << "define internal fastcc void " << symbol << "(ptr noalias readonly %initial, i32 %counter, "
        << "ptr noalias readonly %source, ptr noalias %data, i64 %bytes) noinline \"target-features\"=\""
        << (lanes == 16 ? "+avx512f,+evex512" : "+avx2") << "\" {\nentry:\n";
    for (int i = 0; i < 16; ++i) {
        if (i == 12) continue;
        const auto n = to_string(i);
        out << "  %p" << n << " = getelementptr i32, ptr %initial, i64 " << i << "\n"
            << "  %s" << n << " = load i32, ptr %p" << n << ", align 4\n";
        splat("%s" + n, "%start" + n);
    }
    splat("%counter", "%base");
    out << "  %first = add " << type << " %base, " << vector_constant([](int i) { return i; }) << "\n"
        << "  br label %batch\nbatch:\n"
        << "  %offset = phi i64 [0, %entry], [%next, %write]\n"
        << "  %start12 = phi " << type << " [%first, %entry], [%counters, %write]\n"
        << "  br label %round\nround:\n  %r = phi i32 [0, %batch], [%r.next, %round]\n";
    string state[16];
    for (int i = 0; i < 16; ++i) {
        const auto n = to_string(i);
        state[i] = "%word" + n;
        out << "  " << state[i] << " = phi " << type << " [%start" << n << ", %batch], [%end" << n << ", %round]\n";
    }
    int id = 0;
    auto binary = [&](const char* op, const string& lhs, const string& rhs) {
        const auto result = "%v" + to_string(++id);
        out << "  " << result << " = " << op << " " << type << " " << lhs << ", " << rhs << "\n";
        return result;
    };
    auto step = [&](int a, int b, int d, int shift) {
        state[a] = binary("add", state[a], state[b]);
        const auto x = binary("xor", state[d], state[a]);
        state[d] = "%v" + to_string(++id);
        out << "  " << state[d] << " = call " << type << " " << rotate << "(" << type << " " << x
            << ", " << type << " " << x << ", " << type << " "
            << vector_constant([&](int) { return shift; }) << ")\n";
    };
    for (int diagonal : {0, 1}) {
        for (int shift : {16, 12, 8, 7}) {
            for (int column = 0; column < 4; ++column) {
                const int a = column, b = 4 + ((column + diagonal) & 3);
                const int c = 8 + ((column + 2 * diagonal) & 3), d = 12 + ((column + 3 * diagonal) & 3);
                if (shift == 16 || shift == 8) step(a, b, d, shift);
                else step(c, d, b, shift);
            }
        }
    }
    for (int i = 0; i < 16; ++i)
        out << "  %end" << i << " = or " << type << " " << state[i] << ", zeroinitializer\n";
    out << "  %r.next = add i32 %r, 1\n  %last = icmp eq i32 %r.next, 10\n"
        << "  br i1 %last, label %write, label %round\nwrite:\n";
    for (int i = 0; i < 16; ++i) state[i] = binary("add", state[i], "%start" + to_string(i));

    // Transpose 4 x 4 dwords within each 128-bit lane, then transpose the
    // resulting 128-bit chunks. Each output vector is a contiguous message span.
    auto shuffle = [&](const string& a, const string& b, auto index) {
        const auto result = "%v" + to_string(++id);
        out << "  " << result << " = shufflevector " << type << " " << a << ", " << type << " " << b
            << ", " << type << " " << vector_constant(index) << "\n";
        return result;
    };
    auto unpack = [&](const string& a, const string& b, int width, int high) {
        return shuffle(a, b, [&](int i) {
            return (i / 4) * 4 + 2 * high + (i % 4) / (2 * width) * width + i % width + ((i / width) & 1) * lanes;
        });
    };
    string rows[16];
    for (int i = 0; i < 16; i += 4) {
        for (int half = 0; half < 2; ++half) {
            const auto lo = unpack(state[i], state[i+1], 1, half);
            const auto hi = unpack(state[i+2], state[i+3], 1, half);
            rows[i+2*half] = unpack(lo, hi, 2, 0);
            rows[i+2*half+1] = unpack(lo, hi, 2, 1);
        }
    }
    out << "  %srcBatch = getelementptr i8, ptr %source, i64 %offset\n"
        << "  %dstBatch = getelementptr i8, ptr %data, i64 %offset\n";
    auto write = [&](const string& value, int block, int word) {
        const auto n = to_string(++id);
        const auto displacement = 64 * block + 4 * word;
        out << "  %ptr" << n << " = getelementptr i8, ptr %dstBatch, i64 " << displacement << "\n"
            << "  %from" << n << " = getelementptr i8, ptr %srcBatch, i64 " << displacement << "\n"
            << "  %src" << n << " = load " << type << ", ptr %from" << n << ", align 1\n"
            << "  %xor" << n << " = xor " << type << " %src" << n << ", " << value << "\n"
            << "  store " << type << " %xor" << n << ", ptr %ptr" << n << ", align 1\n";
    };
    for (int col = 0; col < 4; ++col) {
        for (int parity = 0; parity < 2; ++parity) {
            auto pair = [&](int base) {
                return shuffle(rows[base+col], rows[base+4+col], [&](int i) {
                    return (i / (lanes/2)) * lanes + ((i % (lanes/2)) / 4 * 2 + parity) * 4 + i % 4;
                });
            };
            const auto lo = pair(0), hi = pair(8);
            if (lanes == 8) {
                write(lo, col + 4*parity, 0); write(hi, col + 4*parity, 8);
            } else {
                for (int half = 0; half < 2; ++half) {
                    const auto block = shuffle(lo, hi, [&](int i) {
                        return (i / 8) * 16 + ((i % 8) / 4 * 2 + half) * 4 + i % 4;
                    });
                    write(block, col + 4*parity + 8*half, 0);
                }
            }
        }
    }
    out << "  %next = add i64 %offset, " << 64*lanes << "\n"
        << "  %counters = add " << type << " %start12, " << vector_constant([&](int) { return lanes; }) << "\n"
        << "  %done = icmp eq i64 %next, %bytes\n  br i1 %done, label %exit, label %batch\nexit:\n  ret void\n}\n";
}

static bool emit_chacha20_batches(std::ostream& out, const Function& f) {
    // The mangled parameter list distinguishes array element types and ref qualifiers
    // that all lower to ptr. A user method with this signature must keep its own body.
    constexpr std::string_view symbol =
        "b_System_2eSecurity_2eCryptography_2eChaCha20Core_3a_3aTryNativeBatches"
        "_28const_20uint_5b_5d_26_2cuint_2cconst_20byte_5b_5d_26_2cbyte_5b_5d_26_2c_29";
    if (f.name != symbol || f.at.file != "<bolt-stdlib>/System/Security/Cryptography/ChaCha20.bolt" ||
        f.result != Type::I32 || f.parameters != std::vector<Type>{Type::Ptr, Type::Ptr, Type::I32, Type::Ptr, Type::Ptr})
        return false;
    emit_chacha20_kernel(out, 8);
    emit_chacha20_kernel(out, 16);
    // CPUID determines hardware support. XCR0 determines which extended registers
    // the OS preserves. Concurrent callers may publish the same choice.
    out << R"IR(@bolt.chacha20.isa = internal global i8 0, align 1
define internal i8 @bolt.chacha20.detect() cold noinline {
entry:
  %l0 = call {i32,i32,i32,i32} asm sideeffect "cpuid", "={ax},={bx},={cx},={dx},0,2"(i32 0, i32 0)
  %max = extractvalue {i32,i32,i32,i32} %l0, 0
  %leaf7 = icmp uge i32 %max, 7
  br i1 %leaf7, label %features, label %fallback
features:
  %l1 = call {i32,i32,i32,i32} asm sideeffect "cpuid", "={ax},={bx},={cx},={dx},0,2"(i32 1, i32 0)
  %ecx = extractvalue {i32,i32,i32,i32} %l1, 2
  %avxos = and i32 %ecx, 402653184
  %ymm = icmp eq i32 %avxos, 402653184
  br i1 %ymm, label %xcr, label %fallback
xcr:
  %xcr0 = call {i32,i32} asm sideeffect "xgetbv", "={ax},={dx},{cx}"(i32 0)
  %x = extractvalue {i32,i32} %xcr0, 0
  %xy = and i32 %x, 6
  %saved = icmp eq i32 %xy, 6
  br i1 %saved, label %isa, label %fallback
isa:
  %l7 = call {i32,i32,i32,i32} asm sideeffect "cpuid", "={ax},={bx},={cx},={dx},0,2"(i32 7, i32 0)
  %ebx = extractvalue {i32,i32,i32,i32} %l7, 1
  %avx2bit = and i32 %ebx, 32
  %avx2 = icmp ne i32 %avx2bit, 0
  br i1 %avx2, label %widthcheck, label %fallback
widthcheck:
  %zbit = and i32 %ebx, 65536
  %avx512 = icmp ne i32 %zbit, 0
  %xz = and i32 %x, 224
  %zsaved = icmp eq i32 %xz, 224
  %wide = and i1 %avx512, %zsaved
  %choice = select i1 %wide, i8 16, i8 8
  br label %publish
fallback:
  br label %publish
publish:
  %width = phi i8 [%choice, %widthcheck], [1, %fallback]
  store atomic i8 %width, ptr @bolt.chacha20.isa monotonic, align 1
  ret i8 %width
}
)IR";
    out << "define internal i32 " << sym(f.name) << R"IR((ptr %ctx, ptr %stateSlot, i32 %counter, ptr %inputSlot, ptr %outputSlot) {
entry:
  %state = load ptr, ptr %stateSlot, align 1
  %input = load ptr, ptr %inputSlot, align 1
  %output = load ptr, ptr %outputSlot, align 1
  %hasState = icmp ne ptr %state, null
  %hasInput = icmp ne ptr %input, null
  %hasOutput = icmp ne ptr %output, null
  %hasArrays = and i1 %hasInput, %hasOutput
  %valid = and i1 %hasState, %hasArrays
  br i1 %valid, label %lengths, label %fallback
lengths:
  %lenptr = getelementptr i8, ptr %output, i64 )IR" << offsetof(BrSequenceHeader, count) << R"IR(
  %size = load i64, ptr %lenptr
  %inputLenPtr = getelementptr i8, ptr %input, i64 )IR" << offsetof(BrSequenceHeader, count) << R"IR(
  %inputLen = load i64, ptr %inputLenPtr
  %stateLenPtr = getelementptr i8, ptr %state, i64 )IR" << offsetof(BrSequenceHeader, count) << R"IR(
  %stateLen = load i64, ptr %stateLenPtr
  %bytes = and i64 %size, -1024
  %batch = icmp ne i64 %bytes, 0
  %sameLength = icmp eq i64 %inputLen, %size
  %validState = icmp eq i64 %stateLen, 16
  %distinct = icmp ne ptr %input, %output
  %fitsInt = icmp ule i64 %size, 2147483647
  %shape = and i1 %sameLength, %validState
  %usable = and i1 %batch, %distinct
  %sized = and i1 %fitsInt, %shape
  %blocks = lshr i64 %bytes, 6
  %start = zext i32 %counter to i64
  %end = add i64 %start, %blocks
  %inRange = icmp ule i64 %end, 4294967296
  %inBounds = and i1 %usable, %sized
  %ok = and i1 %inBounds, %inRange
  br i1 %ok, label %dispatch, label %fallback
dispatch:
  %cached = load atomic i8, ptr @bolt.chacha20.isa monotonic, align 1
  %unknown = icmp eq i8 %cached, 0
  br i1 %unknown, label %detect, label %ready
detect:
  %detected = call i8 @bolt.chacha20.detect()
  br label %ready
ready:
  %isa = phi i8 [%cached, %dispatch], [%detected, %detect]
  %initial = load ptr, ptr %state
  %source = load ptr, ptr %input
  %data = load ptr, ptr %output
  switch i8 %isa, label %fallback [ i8 8, label %ymm8 i8 16, label %zmm ]
zmm:
  call fastcc void @bolt.chacha20.x16(ptr %initial, i32 %counter, ptr %source, ptr %data, i64 %bytes)
  br label %done
ymm8:
  call fastcc void @bolt.chacha20.x8(ptr %initial, i32 %counter, ptr %source, ptr %data, i64 %bytes)
  br label %done
done:
  %result = trunc i64 %bytes to i32
  ret i32 %result
fallback:
  ret i32 0
}
)IR";
    return true;
}
