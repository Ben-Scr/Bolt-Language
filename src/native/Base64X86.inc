// Called inside the stdlib DecodeBlocks definition on x86-64. Concurrent
// callers may cache the same CPUID result. Both paths use only XMM registers.
inline void emit_x86_base64_decode(std::ostream& out) {
    out << R"IR(entry:
  %cached = load atomic i8, ptr @bolt.base64.isa monotonic, align 1
  switch i8 %cached, label %portable [ i8 0, label %detect  i8 2, label %ssse3 ]
detect:
  %regs = call {i32,i32,i32,i32} asm sideeffect "cpuid", "={ax},={bx},={cx},={dx},0,2"(i32 1, i32 0)
  %ecx = extractvalue {i32,i32,i32,i32} %regs, 2
  %bit = and i32 %ecx, 512
  %present = icmp ne i32 %bit, 0
  %choice = select i1 %present, i8 2, i8 1
  store atomic i8 %choice, ptr @bolt.base64.isa monotonic, align 1
  br i1 %present, label %ssse3, label %portable
ssse3:
  %fast = tail call i64 @bolt.base64.ssse3(ptr %r2, ptr %r3, i64 %r4, i8 %r5)
  ret i64 %fast
portable:
  %generic = tail call i64 @bolt.base64.portable(ptr %r2, ptr %r3, i64 %r4, i8 %r5)
  ret i64 %generic
}
@bolt.base64.isa = internal global i8 0, align 1
declare <16 x i8> @llvm.x86.ssse3.pshuf.b.128(<16 x i8>, <16 x i8>)
declare <8 x i16> @llvm.x86.ssse3.pmadd.ub.sw.128(<16 x i8>, <16 x i8>)
declare <4 x i32> @llvm.x86.sse2.pmadd.wd(<8 x i16>, <8 x i16>)
define internal i64 @bolt.base64.portable(ptr %r2, ptr %r3, i64 %r4, i8 %r5) {
)IR";
    emit_base64_decode_blocks(out);

    // Intersect a high-nibble class with the characters allowed at this low
    // nibble. Alphanumerics use bits 4..6. Punctuation uses low-nibble codes
    // that also select its ASCII-to-sextet offset in the packing step.
    auto allowed_classes = [](bool url) {
        std::string mask = "<";
        for (int low = 0; low < 16; ++low) {
            int classes = 0;
            if (low <= 9) classes |= 16;       // 0..9
            if (low >= 1) classes |= 32;       // A..O / a..o
            if (low <= 10) classes |= 64;      // P..Z / p..z
            if (low == ('+' & 15)) classes |= 8;
            if (low == ('/' & 15)) classes |= 9;
            if (url && low == ('-' & 15)) classes |= 2;
            if (url && low == ('_' & 15)) classes |= 4;
            if (low) mask += ", ";
            mask += "i8 " + std::to_string(classes);
        }
        return mask + ">";
    };
    // Each block uses the same nibble tables and packing shuffle. Inline the
    // helpers so the pair and the scalar remainder share the loaded constants.
    out << "define internal <16 x i8> @bolt.base64.high(<16 x i8> %raw) alwaysinline nounwind \"target-features\"=\"+ssse3\" {\n"
           "  %wide = bitcast <16 x i8> %raw to <8 x i16>\n"
           "  %shift = lshr <8 x i16> %wide, " << codec_splat(8,16,4) << "\n"
           "  %top = bitcast <8 x i16> %shift to <16 x i8>\n"
           "  %hi = and <16 x i8> %top, " << codec_splat(16,8,15) << "\n  ret <16 x i8> %hi\n}\n";
    out << R"IR(define internal <16 x i8> @bolt.base64.classes(<16 x i8> %raw, <16 x i8> %hi, <16 x i8> %allowed) alwaysinline nounwind "target-features"="+ssse3" {
  %class = call <16 x i8> @llvm.x86.ssse3.pshuf.b.128(<16 x i8> <i8 0,i8 0,i8 11,i8 16,i8 32,i8 68,i8 32,i8 64,i8 0,i8 0,i8 0,i8 0,i8 0,i8 0,i8 0,i8 0>, <16 x i8> %hi)
  %mask = call <16 x i8> @llvm.x86.ssse3.pshuf.b.128(<16 x i8> %allowed, <16 x i8> %raw)
  %accepted = and <16 x i8> %class, %mask
  ret <16 x i8> %accepted
}
)IR";
    // PSHUFB ignores index bits 4..6. Alphanumerics retain their high
    // nibble; +, -, / and _ select offsets 10, 0, 11 and 1 respectively.
    out << R"IR(define internal <16 x i8> @bolt.base64.pack(<16 x i8> %raw, <16 x i8> %hi, <16 x i8> %accepted) alwaysinline nounwind "target-features"="+ssse3" {
  %idx = xor <16 x i8> %hi, %accepted
  %delta = call <16 x i8> @llvm.x86.ssse3.pshuf.b.128(<16 x i8> <i8 17,i8 -32,i8 0,i8 4,i8 -65,i8 -65,i8 -71,i8 -71,i8 0,i8 0,i8 19,i8 16,i8 0,i8 0,i8 0,i8 0>, <16 x i8> %idx)
  %values = add <16 x i8> %raw, %delta
  %pairs = call <8 x i16> @llvm.x86.ssse3.pmadd.ub.sw.128(<16 x i8> %values, <16 x i8> <i8 64,i8 1,i8 64,i8 1,i8 64,i8 1,i8 64,i8 1,i8 64,i8 1,i8 64,i8 1,i8 64,i8 1,i8 64,i8 1>)
  %words = call <4 x i32> @llvm.x86.sse2.pmadd.wd(<8 x i16> %pairs, <8 x i16> <i16 4096,i16 1,i16 4096,i16 1,i16 4096,i16 1,i16 4096,i16 1>)
  %lanes = bitcast <4 x i32> %words to <16 x i8>
  %packed = shufflevector <16 x i8> %lanes, <16 x i8> poison, <16 x i32> <i32 2,i32 1,i32 0,i32 6,i32 5,i32 4,i32 10,i32 9,i32 8,i32 14,i32 13,i32 12,i32 0,i32 0,i32 0,i32 0>
  ret <16 x i8> %packed
}
)IR";
    auto emit_classify = [&](std::string_view prefix, std::string_view src) {
        out << "  %" << prefix << "raw = load <16 x i8>, ptr %" << src << ", align 1\n"
            << "  %" << prefix << "hi = call <16 x i8> @bolt.base64.high(<16 x i8> %" << prefix << "raw)\n"
            << "  %" << prefix << "accepted = call <16 x i8> @bolt.base64.classes(<16 x i8> %" << prefix
            << "raw, <16 x i8> %" << prefix << "hi, <16 x i8> %allowed)\n";
    };
    auto emit_invalid = [&](std::string_view prefix) {
        out << "  %" << prefix << "bad = icmp eq <16 x i8> %" << prefix << "accepted, zeroinitializer\n";
    };
    auto emit_pack = [&](std::string_view prefix, bool narrow) {
        out << "  %" << prefix << "packed = call <16 x i8> @bolt.base64.pack(<16 x i8> %" << prefix
            << "raw, <16 x i8> %" << prefix << "hi, <16 x i8> %" << prefix << "accepted)\n";
        if (narrow)
            out << "  %" << prefix << "out12 = shufflevector <16 x i8> %" << prefix
                << "packed, <16 x i8> poison, <12 x i32> <i32 0,i32 1,i32 2,i32 3,i32 4,i32 5,i32 6,i32 7,i32 8,i32 9,i32 10,i32 11>\n";
    };
    out << "define internal i64 @bolt.base64.ssse3(ptr %in, ptr %out, i64 %blocks, i8 %mode) noinline nounwind \"target-features\"=\"+ssse3\" {\n"
           "entry:\n  %url = icmp ne i8 %mode, 0\n"
           "  %allowed = select i1 %url, <16 x i8> " << allowed_classes(true) << ", <16 x i8> " << allowed_classes(false) << "\n";
    out << R"IR(  br label %pairs
pairs:
  %pi = phi i64 [0,%entry], [%pnext,%pairpack]
  %remain = sub nuw i64 %blocks, %pi
  %pair = icmp uge i64 %remain, 2
  br i1 %pair, label %twice, label %rest
twice:
  %read = shl nuw i64 %pi, 4
  %a = getelementptr i8, ptr %in, i64 %read
  %b = getelementptr i8, ptr %a, i64 16
)IR";
    emit_classify("a","a");
    emit_classify("b","b");
    emit_invalid("a");
    emit_invalid("b");
    out << R"IR(  %any = or <16 x i1> %abad, %bbad
  %badbits = bitcast <16 x i1> %any to i16
  %pairOK = icmp eq i16 %badbits, 0
  br i1 %pairOK, label %pairpack, label %rest
pairpack:
)IR";
    // A validated pair owns 24 output bytes. The second store overwrites
    // the final four bytes of the first store and ends exactly at byte 24.
    emit_pack("a",false);
    emit_pack("b",true);
    out << R"IR(  %off = mul nuw i64 %pi, 12
  %out0 = getelementptr i8, ptr %out, i64 %off
  %out1 = getelementptr i8, ptr %out0, i64 12
  store <16 x i8> %apacked, ptr %out0, align 1
  store <12 x i8> %bout12, ptr %out1, align 1
  %pnext = add nuw i64 %pi, 2
  br label %pairs
)IR";
    // Finish a trailing block or replay a rejected pair one block at a time.
    // An invalid second block still publishes precisely the valid first one.
    out << R"IR(rest:
  %j = phi i64 [%pi,%pairs], [%pi,%twice], [%jnext,%singlepack]
  %end = icmp eq i64 %j, %blocks
  br i1 %end, label %done, label %single
single:
  %lastread = shl nuw i64 %j, 4
  %last = getelementptr i8, ptr %in, i64 %lastread
)IR";
    emit_classify("z","last");
    emit_invalid("z");
    out << R"IR(  %lastbits = bitcast <16 x i1> %zbad to i16
  %lastOK = icmp eq i16 %lastbits, 0
  br i1 %lastOK, label %singlepack, label %done
singlepack:
)IR";
    emit_pack("z",true);
    out << R"IR(  %lastoff = mul nuw i64 %j, 12
  %lastout = getelementptr i8, ptr %out, i64 %lastoff
  store <12 x i8> %zout12, ptr %lastout, align 1
  %jnext = add nuw i64 %j, 1
  br label %rest
done:
  ret i64 %j
}
)IR";
}
