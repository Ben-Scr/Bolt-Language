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

    // The high nibble chooses one class bit. The low nibble supplies the
    // mask of classes that admit it. Build both masks from the alphabet.
    auto allowed_classes = [](bool url) {
        std::string mask = "<";
        for (int low = 0; low < 16; ++low) {
            int classes = 0;
            for (int high = 2; high <= 7; ++high) {
                const int ch = high * 16 + low;
                if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
                    (ch >= '0' && ch <= '9') || ch == '+' || ch == '/' ||
                    (url && (ch == '-' || ch == '_'))) classes |= 1 << (high - 2);
            }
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
           "  %lo = and <16 x i8> %raw, " << bytes(15) << "\n"
           "  %class = call <16 x i8> @llvm.x86.ssse3.pshuf.b.128(<16 x i8> <i8 0,i8 0,i8 1,i8 2,i8 4,i8 8,i8 16,i8 32,i8 0,i8 0,i8 0,i8 0,i8 0,i8 0,i8 0,i8 0>, <16 x i8> %hi)\n"
           "  %mask = call <16 x i8> @llvm.x86.ssse3.pshuf.b.128(<16 x i8> %allowed, <16 x i8> %lo)\n"
           "  %accepted = and <16 x i8> %class, %mask\n"
           "  %invalid = icmp eq <16 x i8> %accepted, zeroinitializer\n"
           "  %bits = bitcast <16 x i1> %invalid to i16\n  %valid = icmp eq i16 %bits, 0\n"
           "  br i1 %valid, label %pack, label %done\npack:\n";
    // ASCII '/' uses offset 16, '+' uses 19. URL aliases need two more
    // offsets. Use spare entries in the high-nibble translation table.
    out << "  %slash = icmp eq <16 x i8> %raw, " << bytes('/') << "\n"
           "  %dash = icmp eq <16 x i8> %raw, " << bytes('-') << "\n"
           "  %under = icmp eq <16 x i8> %raw, " << bytes('_') << "\n"
           "  %idx1 = select <16 x i1> %slash, <16 x i8> zeroinitializer, <16 x i8> %hi\n"
           "  %idx2 = select <16 x i1> %dash, <16 x i8> " << bytes(1) << ", <16 x i8> %idx1\n"
           "  %idx = select <16 x i1> %under, <16 x i8> " << bytes(8) << ", <16 x i8> %idx2\n"
           "  %delta = call <16 x i8> @llvm.x86.ssse3.pshuf.b.128(<16 x i8> <i8 16,i8 17,i8 19,i8 4,i8 -65,i8 -65,i8 -71,i8 -71,i8 -32,i8 0,i8 0,i8 0,i8 0,i8 0,i8 0,i8 0>, <16 x i8> %idx)\n"
           "  %values = add <16 x i8> %raw, %delta\n"
           "  %pairs = call <8 x i16> @llvm.x86.ssse3.pmadd.ub.sw.128(<16 x i8> %values, <16 x i8> <i8 64,i8 1,i8 64,i8 1,i8 64,i8 1,i8 64,i8 1,i8 64,i8 1,i8 64,i8 1,i8 64,i8 1,i8 64,i8 1>)\n"
           "  %words = call <4 x i32> @llvm.x86.sse2.pmadd.wd(<8 x i16> %pairs, <8 x i16> <i16 4096,i16 1,i16 4096,i16 1,i16 4096,i16 1,i16 4096,i16 1>)\n"
           "  %lanes = bitcast <4 x i32> %words to <16 x i8>\n"
           "  %packed = shufflevector <16 x i8> %lanes, <16 x i8> poison, <12 x i32> <i32 2,i32 1,i32 0,i32 6,i32 5,i32 4,i32 10,i32 9,i32 8,i32 14,i32 13,i32 12>\n"
           "  %write = mul nuw i64 %i, 12\n  %dst = getelementptr i8, ptr %out, i64 %write\n"
           "  store <12 x i8> %packed, ptr %dst, align 1\n  %next = add nuw i64 %i, 1\n"
           "  br label %test\ndone:\n  ret i64 %i\n}\n";
}
