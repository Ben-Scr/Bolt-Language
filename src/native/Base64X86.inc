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
    auto bytes = [](int n) { return codec_splat(16, 8, n); };
    out << "define internal i64 @bolt.base64.ssse3(ptr %in, ptr %out, i64 %blocks, i8 %mode) noinline nounwind \"target-features\"=\"+ssse3\" {\n"
           "entry:\n  %url = icmp ne i8 %mode, 0\n"
           "  %allowed = select i1 %url, <16 x i8> " << allowed_classes(true) << ", <16 x i8> " << allowed_classes(false) << "\n"
           "  br label %test\ntest:\n  %i = phi i64 [0, %entry], [%next, %pack]\n"
           "  %end = icmp eq i64 %i, %blocks\n  br i1 %end, label %done, label %classify\n"
           "classify:\n  %read = shl nuw i64 %i, 4\n  %src = getelementptr i8, ptr %in, i64 %read\n"
           "  %raw = load <16 x i8>, ptr %src, align 1\n"
           "  %wide = bitcast <16 x i8> %raw to <8 x i16>\n"
           "  %shift = lshr <8 x i16> %wide, " << codec_splat(8,16,4) << "\n"
           "  %top = bitcast <8 x i16> %shift to <16 x i8>\n"
           "  %hi = and <16 x i8> %top, " << bytes(15) << "\n"
           "  %class = call <16 x i8> @llvm.x86.ssse3.pshuf.b.128(<16 x i8> <i8 0,i8 0,i8 11,i8 16,i8 32,i8 68,i8 32,i8 64,i8 0,i8 0,i8 0,i8 0,i8 0,i8 0,i8 0,i8 0>, <16 x i8> %hi)\n"
           "  %mask = call <16 x i8> @llvm.x86.ssse3.pshuf.b.128(<16 x i8> %allowed, <16 x i8> %raw)\n"
           "  %accepted = and <16 x i8> %class, %mask\n"
           "  %invalid = icmp eq <16 x i8> %accepted, zeroinitializer\n"
           "  %bits = bitcast <16 x i1> %invalid to i16\n  %valid = icmp eq i16 %bits, 0\n"
           "  br i1 %valid, label %pack, label %done\npack:\n";
    // PSHUFB ignores index bits 4..6. Alphanumerics retain their high
    // nibble as the index. For +, -, / and _, the indices are respectively
    // 2^8=10, 2^2=0, 2^9=11 and 5^4=1. Invalid bytes never reach this step.
    out << "  %idx = xor <16 x i8> %hi, %accepted\n"
           "  %delta = call <16 x i8> @llvm.x86.ssse3.pshuf.b.128(<16 x i8> <i8 17,i8 -32,i8 0,i8 4,i8 -65,i8 -65,i8 -71,i8 -71,i8 0,i8 0,i8 19,i8 16,i8 0,i8 0,i8 0,i8 0>, <16 x i8> %idx)\n"
           "  %values = add <16 x i8> %raw, %delta\n"
           "  %pairs = call <8 x i16> @llvm.x86.ssse3.pmadd.ub.sw.128(<16 x i8> %values, <16 x i8> <i8 64,i8 1,i8 64,i8 1,i8 64,i8 1,i8 64,i8 1,i8 64,i8 1,i8 64,i8 1,i8 64,i8 1,i8 64,i8 1>)\n"
           "  %words = call <4 x i32> @llvm.x86.sse2.pmadd.wd(<8 x i16> %pairs, <8 x i16> <i16 4096,i16 1,i16 4096,i16 1,i16 4096,i16 1,i16 4096,i16 1>)\n"
           "  %lanes = bitcast <4 x i32> %words to <16 x i8>\n"
           "  %packed = shufflevector <16 x i8> %lanes, <16 x i8> poison, <12 x i32> <i32 2,i32 1,i32 0,i32 6,i32 5,i32 4,i32 10,i32 9,i32 8,i32 14,i32 13,i32 12>\n"
           "  %write = mul nuw i64 %i, 12\n  %dst = getelementptr i8, ptr %out, i64 %write\n"
           "  store <12 x i8> %packed, ptr %dst, align 1\n  %next = add nuw i64 %i, 1\n"
           "  br label %test\ndone:\n  ret i64 %i\n}\n";
}
