#pragma once
#include <bolt/native/IR.hpp>
#include <ostream>
#include <tuple>

namespace bolt::ir {
inline std::string codec_splat(int lanes, int bits, int value) {
    std::string result = "<";
    for (int i = 0; i < lanes; ++i) {
        if (i) result += ", ";
        result += "i" + std::to_string(bits) + " " + std::to_string(value);
    }
    return result + ">";
}

// Return the count of complete 16-byte groups. On a non-alphabet byte,
// leave that group for the scalar decoder and its normal diagnostics.
inline void emit_base64_decode_blocks(std::ostream& out) {
    auto bytes = [](int value) { return codec_splat(16, 8, value); };
    out << "entry:\n  %url = icmp ne i8 %r5, 0\n  br label %test\n"
           "test:\n  %block = phi i64 [0, %entry], [%next, %store]\n"
           "  %end = icmp eq i64 %block, %r4\n  br i1 %end, label %done, label %classify\n"
           "classify:\n  %read = shl nuw i64 %block, 4\n"
           "  %src = getelementptr i8, ptr %r2, i64 %read\n"
           "  %raw = load <16 x i8>, ptr %src, align 1\n"
           "  %folded = or <16 x i8> %raw, " << bytes(32) << "\n"
           "  %letter = sub <16 x i8> %folded, " << bytes('a') << "\n"
           "  %digit = sub <16 x i8> %raw, " << bytes('0') << "\n"
           "  %isletter = icmp ult <16 x i8> %letter, " << bytes(26) << "\n"
           "  %isdigit = icmp ult <16 x i8> %digit, " << bytes(10) << "\n"
           "  %plus = icmp eq <16 x i8> %raw, " << bytes('+') << "\n"
           "  %slash = icmp eq <16 x i8> %raw, " << bytes('/') << "\n"
           "  %minus = icmp eq <16 x i8> %raw, " << bytes('-') << "\n"
           "  %under = icmp eq <16 x i8> %raw, " << bytes('_') << "\n"
           "  %std = or <16 x i1> %plus, %slash\n"
           "  %aliases = or <16 x i1> %minus, %under\n"
           "  %allowed = select i1 %url, <16 x i1> %aliases, <16 x i1> zeroinitializer\n"
           "  %punct = or <16 x i1> %std, %allowed\n"
           "  %alnum = or <16 x i1> %isletter, %isdigit\n"
           "  %valid = or <16 x i1> %alnum, %punct\n"
           "  %mask = bitcast <16 x i1> %valid to i16\n"
           "  %ok = icmp eq i16 %mask, -1\n  br i1 %ok, label %store, label %done\n"
           "store:\n  %lower = icmp uge <16 x i8> %raw, " << bytes('a') << "\n"
           "  %offset = select <16 x i1> %lower, <16 x i8> " << bytes(26) << ", <16 x i8> zeroinitializer\n"
           "  %letters = add <16 x i8> %letter, %offset\n"
           "  %digits = add <16 x i8> %digit, " << bytes(52) << "\n"
           "  %is62 = or <16 x i1> %plus, %minus\n"
           "  %special = select <16 x i1> %is62, <16 x i8> " << bytes(62) << ", <16 x i8> " << bytes(63) << "\n"
           "  %other = select <16 x i1> %isdigit, <16 x i8> %digits, <16 x i8> %special\n"
           "  %sextets = select <16 x i1> %isletter, <16 x i8> %letters, <16 x i8> %other\n";
    // Combine adjacent sextets into 12-bit pairs, then combine pairs into
    // 24-bit words. The little-endian targets below store the high byte first.
    out << "  %two = bitcast <16 x i8> %sextets to <8 x i16>\n"
           "  %first = and <8 x i16> %two, " << codec_splat(8,16,63) << "\n"
           "  %high = shl <8 x i16> %first, " << codec_splat(8,16,6) << "\n"
           "  %low = lshr <8 x i16> %two, " << codec_splat(8,16,8) << "\n"
           "  %pairs = or <8 x i16> %high, %low\n"
           "  %four = bitcast <8 x i16> %pairs to <4 x i32>\n"
           "  %firstpair = and <4 x i32> %four, " << codec_splat(4,32,4095) << "\n"
           "  %upper = shl <4 x i32> %firstpair, " << codec_splat(4,32,12) << "\n"
           "  %lowerpair = lshr <4 x i32> %four, " << codec_splat(4,32,16) << "\n"
           "  %words = or <4 x i32> %upper, %lowerpair\n"
           "  %lanes = bitcast <4 x i32> %words to <16 x i8>\n"
           "  %decoded = shufflevector <16 x i8> %lanes, <16 x i8> poison, "
           "<12 x i32> <i32 2,i32 1,i32 0,i32 6,i32 5,i32 4,i32 10,i32 9,i32 8,i32 14,i32 13,i32 12>\n"
           "  %write = mul nuw i64 %block, 12\n  %dst = getelementptr i8, ptr %r3, i64 %write\n"
           "  store <12 x i8> %decoded, ptr %dst, align 1\n"
           "  %next = add nuw i64 %block, 1\n  br label %test\n"
           "done:\n  ret i64 %block\n}\n";
}

#include "Base64X86.inc"

// These private helpers receive the addresses of the first elements of two
// distinct byte arrays. Their callers have checked the complete block count
// against the input length and allocated the exact output capacity.
inline void emit_codec_blocks(std::ostream& out, Function::CodecBlocks encoding, bool x86) {
    if (encoding == Function::CodecBlocks::Base64Decode) {
        if (x86) emit_x86_base64_decode(out);
        else emit_base64_decode_blocks(out);
        return;
    }
    const bool base64 = encoding == Function::CodecBlocks::Base64;
    const int input_width = base64 ? 12 : 16;
    const int output_width = base64 ? 16 : 32;
    out << "entry:\n  %flag = icmp ne i8 %r5, 0\n  %empty = icmp eq i64 %r4, 0\n"
           "  br i1 %empty, label %done, label %loop\nloop:\n"
           "  %block = phi i64 [0, %entry], [%next, %loop]\n"
           "  %read = mul nuw i64 %block, " << input_width << "\n"
           "  %write = mul nuw i64 %block, " << output_width << "\n"
           "  %src = getelementptr i8, ptr %r2, i64 %read\n"
           "  %dst = getelementptr i8, ptr %r3, i64 %write\n"
           "  %raw = load <" << input_width << " x i8>, ptr %src, align 1\n";
    if (base64) {
        // A triplet a,b,c becomes two overlapping 16-bit words: (a,b)
        // and (b,c). Each contains two adjacent six-bit digits.
        out << "  %ordered = shufflevector <12 x i8> %raw, <12 x i8> poison, "
               "<16 x i32> <i32 1,i32 0,i32 2,i32 1,i32 4,i32 3,i32 5,i32 4,"
               "i32 7,i32 6,i32 8,i32 7,i32 10,i32 9,i32 11,i32 10>\n"
               "  %words = bitcast <16 x i8> %ordered to <4 x i32>\n"
               "  %highBits = and <4 x i32> %words, " << codec_splat(4,32,0x0fc0fc00) << "\n"
               "  %lowBits = and <4 x i32> %words, " << codec_splat(4,32,0x003f03f0) << "\n"
               "  %highWords = bitcast <4 x i32> %highBits to <8 x i16>\n"
               "  %lowWords = bitcast <4 x i32> %lowBits to <8 x i16>\n"
               "  %wide = zext <8 x i16> %highWords to <8 x i32>\n"
               "  %product = mul <8 x i32> %wide, <i32 64,i32 1024,i32 64,i32 1024,i32 64,i32 1024,i32 64,i32 1024>\n"
               "  %top = lshr <8 x i32> %product, " << codec_splat(8,32,16) << "\n"
               "  %even = trunc <8 x i32> %top to <8 x i16>\n"
               "  %odd = mul <8 x i16> %lowWords, <i16 16,i16 256,i16 16,i16 256,i16 16,i16 256,i16 16,i16 256>\n"
               "  %digits = or <8 x i16> %even, %odd\n"
               "  %values = bitcast <8 x i16> %digits to <16 x i8>\n"
               "  %upper = add <16 x i8> %values, " << codec_splat(16,8,65) << "\n";
        // Apply just the changes of offset at the four alphabet boundaries.
        std::string previous = "upper";
        for (auto [limit, delta, url_delta] : {std::tuple{25,6,6}, {51,-75,-75}, {61,-15,-13}, {62,3,49}}) {
            const auto id = std::to_string(limit);
            const auto next = limit==62 ? "ascii" : "sum"+id;
            out << "  %over" << id << " = icmp sgt <16 x i8> %values, " << codec_splat(16,8,limit) << "\n";
            auto adjust = codec_splat(16,8,delta);
            if (delta != url_delta) {
                out << "  %delta" << id << " = select i1 %flag, <16 x i8> " << codec_splat(16,8,url_delta)
                    << ", <16 x i8> " << adjust << "\n";
                adjust = "%delta"+id;
            }
            out << "  %adjust" << id << " = select <16 x i1> %over" << id << ", <16 x i8> "
                << adjust << ", <16 x i8> zeroinitializer\n  %" << next << " = add <16 x i8> %"
                << previous << ", %adjust" << id << "\n";
            previous = next;
        }
    } else {
        out << "  %high = lshr <16 x i8> %raw, " << codec_splat(16,8,4) << "\n"
               "  %low = and <16 x i8> %raw, " << codec_splat(16,8,15) << "\n"
               "  %nibbles = shufflevector <16 x i8> %high, <16 x i8> %low, <32 x i32> <";
        for (int i=0;i<16;++i) {
            if(i) out << ", ";
            out << "i32 " << i << ", i32 " << 16+i;
        }
        out << ">\n  %digit = icmp ult <32 x i8> %nibbles, " << codec_splat(32,8,10) << "\n"
               "  %letters = select i1 %flag, <32 x i8> " << codec_splat(32,8,55)
            << ", <32 x i8> " << codec_splat(32,8,87) << "\n"
               "  %offset = select <32 x i1> %digit, <32 x i8> " << codec_splat(32,8,48)
            << ", <32 x i8> %letters\n  %ascii = add <32 x i8> %nibbles, %offset\n";
    }
    out << "  store <" << output_width << " x i8> %ascii, ptr %dst, align 1\n"
           "  %next = add nuw i64 %block, 1\n"
           "  %again = icmp ult i64 %next, %r4\n"
           "  br i1 %again, label %loop, label %done\ndone:\n  ret i64 %r4\n}\n";
}
} // namespace bolt::ir
