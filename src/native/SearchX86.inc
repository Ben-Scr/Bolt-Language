// Runtime-selected AVX2 kernels for x86-64 release code. Release code targets
// baseline x86-64, so each kernel body first asks @bolt.avx2.available, which
// caches whether CPUID reports AVX2 and the OS has enabled YMM state (XCR0).

// Emitted once per module that uses any of the kernels below.
inline void emit_x86_avx2_probe(std::ostream& out) {
    out << R"IR(@bolt.avx2.state = internal global i8 0, align 1
define internal i1 @bolt.avx2.available() nounwind {
entry:
  %cached = load atomic i8, ptr @bolt.avx2.state monotonic, align 1
  switch i8 %cached, label %absent [ i8 0, label %detect  i8 2, label %present ]
detect:
  %leaf0 = call {i32,i32,i32,i32} asm sideeffect "cpuid", "={ax},={bx},={cx},={dx},0,2"(i32 0, i32 0)
  %max = extractvalue {i32,i32,i32,i32} %leaf0, 0
  %has7 = icmp uge i32 %max, 7
  br i1 %has7, label %leaf1, label %unsupported
leaf1:
  %regs1 = call {i32,i32,i32,i32} asm sideeffect "cpuid", "={ax},={bx},={cx},={dx},0,2"(i32 1, i32 0)
  %ecx1 = extractvalue {i32,i32,i32,i32} %regs1, 2
  %osxsave.avx = and i32 %ecx1, 402653184
  %ymm.capable = icmp eq i32 %osxsave.avx, 402653184
  br i1 %ymm.capable, label %xcr0, label %unsupported
xcr0:
  %xcr = call {i32,i32} asm sideeffect "xgetbv", "={ax},={dx},{cx}"(i32 0)
  %xcr.low = extractvalue {i32,i32} %xcr, 0
  %ymm.state = and i32 %xcr.low, 6
  %ymm.enabled = icmp eq i32 %ymm.state, 6
  br i1 %ymm.enabled, label %leaf7, label %unsupported
leaf7:
  %regs7 = call {i32,i32,i32,i32} asm sideeffect "cpuid", "={ax},={bx},={cx},={dx},0,2"(i32 7, i32 0)
  %ebx7 = extractvalue {i32,i32,i32,i32} %regs7, 1
  %avx2.bit = and i32 %ebx7, 32
  %avx2 = icmp ne i32 %avx2.bit, 0
  %choice = select i1 %avx2, i8 2, i8 1
  store atomic i8 %choice, ptr @bolt.avx2.state monotonic, align 1
  ret i1 %avx2
unsupported:
  store atomic i8 1, ptr @bolt.avx2.state monotonic, align 1
  ret i1 false
present:
  ret i1 true
absent:
  ret i1 false
}
)IR";
}

// Body of Bolt.Runtime.SequenceSearch.SkipUnmatched.
// Parameters: %r2 data, %r3 element count, %r4 key bytes, %r5 element width.
// The kernel skips 128-byte groups without a match and returns the index of the
// first group that may contain one. The caller resolves the exact element and
// the tail, so the kernel never reads past the last complete group.
inline void emit_x86_search_skip(std::ostream& out) {
    out << R"IR(entry:
  %avx2 = call i1 @bolt.avx2.available()
  br i1 %avx2, label %fast, label %portable
fast:
  %skipped = tail call i64 @bolt.search.avx2(ptr %r2, i64 %r3, ptr %r4, i64 %r5)
  ret i64 %skipped
portable:
  ret i64 0
}
define internal i64 @bolt.search.avx2(ptr %data, i64 %count, ptr %key, i64 %width) noinline nounwind "target-features"="+avx,+avx2" {
entry:
  switch i64 %width, label %w8 [ i64 1, label %w1  i64 2, label %w2  i64 4, label %w4 ]
)IR";
    // One block per element width. Each loop iteration compares four YMM
    // vectors, 128 bytes, and leaves at the first group with any equal lane.
    for (const int width : {1, 2, 4, 8}) {
        const int bits = width * 8, lanes = 32 / width, group = 128 / width;
        const auto w = "w" + std::to_string(width);
        const auto element = "i" + std::to_string(bits);
        const auto vector = "<" + std::to_string(lanes) + " x " + element + ">";
        const auto mask = "<" + std::to_string(lanes) + " x i1>";
        out << w << ":\n"
            << "  %" << w << ".key = load " << element << ", ptr %key, align 1\n"
            << "  %" << w << ".one = insertelement " << vector << " poison, " << element << " %" << w << ".key, i64 0\n"
            << "  %" << w << ".splat = shufflevector " << vector << " %" << w << ".one, " << vector
            << " poison, <" << lanes << " x i32> zeroinitializer\n"
            << "  br label %" << w << ".test\n"
            << w << ".test:\n"
            << "  %" << w << ".i = phi i64 [0, %" << w << "], [%" << w << ".next, %" << w << ".miss]\n"
            << "  %" << w << ".rest = sub i64 %count, %" << w << ".i\n"
            << "  %" << w << ".full = icmp uge i64 %" << w << ".rest, " << group << "\n"
            << "  br i1 %" << w << ".full, label %" << w << ".body, label %" << w << ".done\n"
            << w << ".body:\n"
            << "  %" << w << ".base = getelementptr " << element << ", ptr %data, i64 %" << w << ".i\n";
        for (int part = 0; part < 4; ++part) {
            const auto p = "%" + w + ".p" + std::to_string(part);
            const auto v = "%" + w + ".v" + std::to_string(part);
            const auto c = "%" + w + ".c" + std::to_string(part);
            out << "  " << p << " = getelementptr i8, ptr %" << w << ".base, i64 " << part * 32 << "\n"
                << "  " << v << " = load " << vector << ", ptr " << p << ", align 1\n"
                << "  " << c << " = icmp eq " << vector << " " << v << ", %" << w << ".splat\n";
        }
        out << "  %" << w << ".low = or " << mask << " %" << w << ".c0, %" << w << ".c1\n"
            << "  %" << w << ".high = or " << mask << " %" << w << ".c2, %" << w << ".c3\n"
            << "  %" << w << ".any = or " << mask << " %" << w << ".low, %" << w << ".high\n"
            << "  %" << w << ".bits = bitcast " << mask << " %" << w << ".any to i" << lanes << "\n"
            << "  %" << w << ".hit = icmp ne i" << lanes << " %" << w << ".bits, 0\n"
            << "  br i1 %" << w << ".hit, label %" << w << ".done, label %" << w << ".miss\n"
            << w << ".miss:\n"
            << "  %" << w << ".next = add nuw i64 %" << w << ".i, " << group << "\n"
            << "  br label %" << w << ".test\n"
            << w << ".done:\n"
            << "  ret i64 %" << w << ".i\n";
    }
    out << "}\n";
}

// Body of Bolt.Runtime.SequenceSearch.SumInt32.
// Parameters: %r2 data, %r3 element count, %r4 destination of the i64 sum.
// The caller has proven that no partial sum overflows. With AVX2 the kernel
// adds every element and returns the count. Otherwise it consumes nothing and
// the caller's baseline loop performs the reduction.
inline void emit_x86_sum_int32(std::ostream& out) {
    out << R"IR(entry:
  %avx2 = call i1 @bolt.avx2.available()
  br i1 %avx2, label %fast, label %portable
fast:
  %sum = call i64 @bolt.sum.i32.avx2(ptr %r2, i64 %r3)
  store i64 %sum, ptr %r4, align 1
  ret i64 %r3
portable:
  ret i64 0
}
define internal i64 @bolt.sum.i32.avx2(ptr %data, i64 %count) noinline nounwind "target-features"="+avx,+avx2" {
entry:
  %empty = icmp eq i64 %count, 0
  br i1 %empty, label %done, label %loop
loop:
  %i = phi i64 [0, %entry], [%next, %loop]
  %acc = phi i64 [0, %entry], [%add, %loop]
  %p = getelementptr i32, ptr %data, i64 %i
  %v = load i32, ptr %p, align 1
  %wide = sext i32 %v to i64
  %add = add nsw i64 %acc, %wide
  %next = add nuw i64 %i, 1
  %more = icmp ult i64 %next, %count
  br i1 %more, label %loop, label %done
done:
  %total = phi i64 [0, %entry], [%add, %loop]
  ret i64 %total
}
)IR";
}

// Body of Bolt.Runtime.StandaloneStrings.SkipSearchBlocks.
// Parameters: %r2 data, %r3 cursor, %r4 block end, %r5 pattern tail offset,
// %r6 first pattern byte, %r7 last pattern byte. Skips ASCII bytes at which
// the first and last pattern bytes do not both match, 32 positions at a time.
// Returns the first other position, or one at or past the block end when
// there is none. The caller's bound keeps both 32-byte loads inside the text.
inline void emit_x86_text_skip(std::ostream& out) {
    out << R"IR(entry:
  %avx2 = call i1 @bolt.avx2.available()
  br i1 %avx2, label %fast, label %portable
fast:
  %skipped = tail call i64 @bolt.text.skip.avx2(ptr %r2, i64 %r3, i64 %r4, i64 %r5, i8 %r6, i8 %r7)
  ret i64 %skipped
portable:
  ret i64 %r3
}
define internal i64 @bolt.text.skip.avx2(ptr %data, i64 %cursor, i64 %end, i64 %tail, i8 %first, i8 %last) noinline nounwind "target-features"="+avx,+avx2" {
entry:
  %f.one = insertelement <32 x i8> poison, i8 %first, i64 0
  %f.all = shufflevector <32 x i8> %f.one, <32 x i8> poison, <32 x i32> zeroinitializer
  %l.one = insertelement <32 x i8> poison, i8 %last, i64 0
  %l.all = shufflevector <32 x i8> %l.one, <32 x i8> poison, <32 x i32> zeroinitializer
  br label %test
test:
  %at = phi i64 [%cursor, %entry], [%next, %skip]
  %more = icmp ult i64 %at, %end
  br i1 %more, label %body, label %done
body:
  %p = getelementptr i8, ptr %data, i64 %at
  %v = load <32 x i8>, ptr %p, align 1
  %q = getelementptr i8, ptr %p, i64 %tail
  %w = load <32 x i8>, ptr %q, align 1
  %wide = icmp slt <32 x i8> %v, zeroinitializer
  %head = icmp eq <32 x i8> %v, %f.all
  %foot = icmp eq <32 x i8> %w, %l.all
  %both = and <32 x i1> %head, %foot
  %stop = or <32 x i1> %wide, %both
  %bits = bitcast <32 x i1> %stop to i32
  %hit = icmp ne i32 %bits, 0
  br i1 %hit, label %found, label %skip
skip:
  %next = add nuw i64 %at, 32
  br label %test
found:
  %zeros = call i32 @llvm.cttz.i32(i32 %bits, i1 true)
  %distance = zext i32 %zeros to i64
  %exact = add nuw i64 %at, %distance
  ret i64 %exact
done:
  ret i64 %at
}
declare i32 @llvm.cttz.i32(i32, i1 immarg)
)IR";
}

// Body of Bolt.Runtime.SequenceSearch.SkipStrided.
// Parameters: %r2 data, %r3 first element index (a multiple of 16), %r4 element
// count, %r5 key bytes, %r6 key width (4 or 8), %r7 element stride in bytes.
// The key field starts each element and the stride is a multiple of the width,
// so every key field is one lane of the 32-byte loads that cover 16 elements.
// A group is skipped when no lane at all equals the key. Other fields can
// produce a false stop, so the caller still compares the 16 key fields of the
// returned group. Only complete groups are read.
inline void emit_x86_strided_skip(std::ostream& out) {
    out << R"IR(entry:
  %avx2 = call i1 @bolt.avx2.available()
  br i1 %avx2, label %fast, label %portable
fast:
  %skipped = tail call i64 @bolt.search.strided.avx2(ptr %r2, i64 %r3, i64 %r4, ptr %r5, i64 %r6, i64 %r7)
  ret i64 %skipped
portable:
  ret i64 %r3
}
define internal i64 @bolt.search.strided.avx2(ptr %data, i64 %start, i64 %count, ptr %key, i64 %width, i64 %stride) noinline nounwind "target-features"="+avx,+avx2" {
entry:
  %rem = urem i64 %stride, %width
  %aligned = icmp eq i64 %rem, 0
  %bytes = shl i64 %stride, 4
  switch i64 %width, label %none [ i64 4, label %c4  i64 8, label %c8 ]
none:
  ret i64 %start
)IR";
    for (const int width : {4, 8}) {
        const int lanes = 32 / width;
        const auto w = "w" + std::to_string(width);
        const auto element = "i" + std::to_string(width * 8);
        const auto vector = "<" + std::to_string(lanes) + " x " + element + ">";
        const auto mask = "<" + std::to_string(lanes) + " x i1>";
        out << "c" << width << ":\n  br i1 %aligned, label %" << w << ", label %none\n"
            << w << ":\n"
            << "  %" << w << ".key = load " << element << ", ptr %key, align 1\n"
            << "  %" << w << ".one = insertelement " << vector << " poison, " << element << " %" << w << ".key, i64 0\n"
            << "  %" << w << ".splat = shufflevector " << vector << " %" << w << ".one, " << vector
            << " poison, <" << lanes << " x i32> zeroinitializer\n"
            << "  br label %" << w << ".group\n"
            << w << ".group:\n"
            << "  %" << w << ".i = phi i64 [%start, %" << w << "], [%" << w << ".next, %" << w << ".miss]\n"
            << "  %" << w << ".rest = sub i64 %count, %" << w << ".i\n"
            << "  %" << w << ".full = icmp uge i64 %" << w << ".rest, 16\n"
            << "  br i1 %" << w << ".full, label %" << w << ".first, label %" << w << ".done\n"
            << w << ".first:\n"
            << "  %" << w << ".offset = mul i64 %" << w << ".i, %stride\n"
            << "  %" << w << ".base = getelementptr i8, ptr %data, i64 %" << w << ".offset\n"
            << "  br label %" << w << ".scan\n"
            << w << ".scan:\n"
            << "  %" << w << ".at = phi i64 [0, %" << w << ".first], [%" << w << ".after, %" << w << ".scan]\n"
            << "  %" << w << ".seen = phi " << mask << " [zeroinitializer, %" << w << ".first], [%" << w << ".any, %" << w << ".scan]\n"
            << "  %" << w << ".p = getelementptr i8, ptr %" << w << ".base, i64 %" << w << ".at\n"
            << "  %" << w << ".v = load " << vector << ", ptr %" << w << ".p, align 1\n"
            << "  %" << w << ".eq = icmp eq " << vector << " %" << w << ".v, %" << w << ".splat\n"
            << "  %" << w << ".any = or " << mask << " %" << w << ".seen, %" << w << ".eq\n"
            << "  %" << w << ".after = add nuw i64 %" << w << ".at, 32\n"
            << "  %" << w << ".more = icmp ult i64 %" << w << ".after, %bytes\n"
            << "  br i1 %" << w << ".more, label %" << w << ".scan, label %" << w << ".test\n"
            << w << ".test:\n"
            << "  %" << w << ".bits = bitcast " << mask << " %" << w << ".any to i" << lanes << "\n"
            << "  %" << w << ".hit = icmp ne i" << lanes << " %" << w << ".bits, 0\n"
            << "  br i1 %" << w << ".hit, label %" << w << ".done, label %" << w << ".miss\n"
            << w << ".miss:\n"
            << "  %" << w << ".next = add nuw i64 %" << w << ".i, 16\n"
            << "  br label %" << w << ".group\n"
            << w << ".done:\n"
            << "  ret i64 %" << w << ".i\n";
    }
    out << "}\n";
}
