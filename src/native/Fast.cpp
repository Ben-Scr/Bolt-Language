#include <unordered_set>
#include <bolt/native/IR.hpp>
#include "Dwarf.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#if (defined(_M_ARM64) || defined(__aarch64__)) && !defined(_M_ARM64EC) && !defined(__arm64ec__)
#define BOLT_USE_WINDOWS_ARM64_FAST 1
#endif
#if (defined(BOLT_USE_WINDOWS_ARM64_FAST) || defined(_M_X64) || defined(__x86_64__)) && !defined(_M_ARM64EC) && !defined(__arm64ec__)
#define BOLT_USE_WINDOWS_UNWIND 1
#endif
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

#if defined(__APPLE__) && defined(__aarch64__)
#include "AppleJit.hpp"
#endif

namespace bolt::native_backend {
namespace {
using namespace ir;
using namespace detail;
constexpr int ax=0,cx=1,dx=2,sp=4,bp=5,si=6,di=7,r8=8,r9=9,r10=10,r11=11;
std::size_t aligned(std::size_t v,std::size_t a){return (v+a-1)/a*a;}
struct Argument { int reg=-1; bool fp=false; std::size_t stack=0; };
std::vector<Argument> arguments(const std::vector<Type>& types,std::size_t& stack,bool windows_abi) {
    std::vector<Argument> result;unsigned integers=0,floats=0;stack=windows_abi?32:0;
    static constexpr int sysv[]={di,si,dx,cx,r8,r9};static constexpr int win[]={cx,dx,r8,r9};
    for(std::size_t j=0;j<types.size();++j){Argument a;a.fp=floating(types[j]);
        if(windows_abi){if(j<4)a.reg=a.fp?static_cast<int>(j):win[j];else{a.stack=stack;stack+=8;}}
        else if(a.fp&&floats<8)a.reg=static_cast<int>(floats++);
        else if(!a.fp&&integers<6)a.reg=sysv[integers++];
        else{a.stack=stack;stack+=8;}
        result.push_back(a);
    }
    return result;
}
class Encoder {
    const Module& module;
    const bool windows_abi;
    DebugRecorder* debug;
    Image image;
    // ELF default-visibility functions can resolve in another shared image.
    // Obtain their addresses through data relocations, including definitions.
    std::unordered_set<std::string> exported_addresses;
    std::map<std::string,const External*> externals;
    std::map<std::string,std::string> import_slots;
    const Function* f=nullptr;
    struct Slot {
        enum Kind { Value, LocalAddress, Constant, Register } kind = Value;
        std::int32_t offset = 0;
        std::uint64_t bits = 0;
    };
    std::vector<Slot> slots;
    std::vector<std::size_t> uses;
    std::vector<std::size_t> labels;
    std::vector<std::pair<std::size_t,Label>> jumps;
    Bytes& code(){return image.text;}
    void byte(unsigned v){code().u8(static_cast<std::uint8_t>(v));}
    void rex(bool wide,int reg=0,int base=0){auto v=0x40|(wide?8:0)|((reg&8)?4:0)|((base&8)?1:0);if(v!=0x40)byte(static_cast<unsigned>(v));}
    void modrm(unsigned mod,int reg,int base){byte((mod<<6)|((reg&7)<<3)|(base&7));}
    void memory(int reg,int base,std::int32_t disp,int index_shift=-1){
        // RBP/R13 require an explicit displacement even at offset zero.
        const unsigned mod = disp == 0 && (base & 7) != bp ? 0 : disp >= -128 && disp <= 127 ? 1 : 2;
        modrm(mod,reg,index_shift>=0?sp:base);
        if(index_shift>=0)byte((index_shift<<6)|(dx<<3)|(base&7));
        else if((base&7)==sp)byte(0x24);
        if(mod==1)byte(static_cast<std::uint8_t>(disp));
        if(mod==2)code().u32(static_cast<std::uint32_t>(disp));
    }
    std::int32_t home(Reg r) const {return slots[r].offset;}
    int assigned_register(Reg r) const {return slots[r].kind==Slot::Register ? slots[r].offset : -1;}
    Type type(Reg r){return f->registers.at(r);}
    void immediate(int dst,std::uint64_t n){
        const bool wide = n > std::numeric_limits<std::uint32_t>::max();
        rex(wide,0,dst);byte(0xb8+(dst&7));
        if(wide)code().u64(n);else code().u32(static_cast<std::uint32_t>(n));
    }
    void move(int dst,int src){rex(true,src,dst);byte(0x89);modrm(3,src,dst);}
    void load_memory(int dst,int base,std::int32_t disp,unsigned size,bool sign=false,int index_shift=-1){
        if(size==1||size==2){rex(sign,dst,base);byte(0x0f);byte(sign?(size==1?0xbe:0xbf):(size==1?0xb6:0xb7));memory(dst,base,disp,index_shift);}
        else{rex(size==8||sign,dst,base);byte(size==4&&sign?0x63:0x8b);memory(dst,base,disp,index_shift);}
    }
    void store_memory(int base,std::int32_t disp,int src,unsigned size,int index_shift=-1){
        if(size==2)byte(0x66);if(size==1&&src>=4&&src<8)byte(0x40);else rex(size==8,src,base);
        byte(size==1?0x88:0x89);memory(src,base,disp,index_shift);
    }
    void load(int dst,Reg r,bool sign=false){
        const auto& slot = slots[r];
        const auto size = width(type(r));
        if (slot.kind == Slot::Value) {load_memory(dst,bp,slot.offset,size,sign);return;}
        if (slot.kind == Slot::LocalAddress) {lea(dst,bp,slot.offset);return;}
        if (slot.kind == Slot::Register) {
            const auto src=slot.offset;
            if(size<=2){
                rex(sign,dst,src);byte(0x0f);
                byte(sign?(size==1?0xbe:0xbf):(size==1?0xb6:0xb7));modrm(3,dst,src);
            }else{
                rex(size==8||sign,dst,src);byte(size==4&&sign?0x63:0x8b);modrm(3,dst,src);
            }
            return;
        }
        auto bits = slot.bits;
        if (size < 8) {
            const auto mask = (std::uint64_t{1} << (size * 8)) - 1;
            bits &= mask;
            if (sign && bits > (mask >> 1)) bits |= ~mask;
        }
        immediate(dst,bits);
    }
    void save(Reg r,int src=ax){
        if(!uses[r])return;
        if(slots[r].kind==Slot::Register){if(slots[r].offset!=src)move(slots[r].offset,src);}
        else store_memory(bp,home(r),src,8);
    }
    void lea(int dst,int base,std::int32_t disp){rex(true,dst,base);byte(0x8d);memory(dst,base,disp);}
    void fp_memory(bool store,int xmm,int base,std::int32_t disp,Type ty){byte(ty==Type::F32?0xf3:0xf2);rex(false,xmm,base);byte(0x0f);byte(store?0x11:0x10);memory(xmm,base,disp);}
    void fp_load(int xmm,Reg r){fp_memory(false,xmm,bp,home(r),type(r));}
    void fp_save(Reg r,int xmm=0){if(uses[r])fp_memory(true,xmm,bp,home(r),type(r));}
    void setcc(unsigned condition,int dst){if(dst>=4)rex(false,0,dst);byte(0x0f);byte(condition);modrm(3,0,dst);rex(false,dst,dst);byte(0x0f);byte(0xb6);modrm(3,dst,dst);}
    void relative(const std::string& target,bool branch=false){auto p=code().size();code().u32(0);image.fixups.push_back({1,p,RelocKind::Relative32,target,0,branch});}
    std::string imported(const std::string& target){auto i=import_slots.find(target);if(i!=import_slots.end())return i->second;
        const auto name="b_import_"+std::to_string(import_slots.size());import_slots[target]=name;image.data.align(8);auto offset=image.data.size();image.data.u64(0);image.symbols.push_back({name,2,offset,8,false,false});image.fixups.push_back({2,offset,RelocKind::Absolute64,target,0});return name;}
    void address(int dst,const std::string& name){
        const bool indirect=externals.contains(name) || exported_addresses.contains(name);
        rex(true,dst);byte(indirect?0x8b:0x8d);modrm(0,dst,5);
        relative(indirect?imported(name):name);
    }
    void branch(Label label,unsigned condition=0){if(condition){byte(0x0f);byte(condition);}else byte(0xe9);jumps.emplace_back(code().size(),label);code().u32(0);}
    void compare_zero(Reg r){load(ax,r);byte(0x48);byte(0x85);byte(0xc0);}
    // The integer ALU instruction groups share the same operation numbering.
    // Fold the right operand into the operation when x86 can address it directly.
    int alu(unsigned group,Reg lhs,Reg rhs,int dest){
        const bool commutative=group!=5 && group!=7;
        if(commutative && (slots[lhs].kind==Slot::Constant || assigned_register(rhs)==dest))std::swap(lhs,rhs);
        if(dest==assigned_register(rhs) && dest!=assigned_register(lhs))dest=ax;
        const auto n=width(type(lhs));
        const auto& operand=slots[rhs];
        if(assigned_register(lhs)!=dest)load(dest,lhs);
        if(operand.kind==Slot::Constant){
            const auto bits=operand.bits;
            const auto mask=n==8 ? UINT64_MAX : (std::uint64_t{1}<<(n*8))-1;
            const bool fits_byte=(static_cast<std::uint64_t>(static_cast<std::int8_t>(bits))&mask)==(bits&mask);
            if(n<8 || static_cast<std::uint64_t>(static_cast<std::int32_t>(bits))==bits){
                if(n==2)byte(0x66);
                rex(n==8,0,dest);
                if(n>1 && fits_byte){
                    byte(0x83);modrm(3,group,dest);byte(static_cast<unsigned>(bits));
                }else{
                    if(dest==ax)byte(group*8+(n==1?4:5)); // AL/AX/EAX/RAX, immediate
                    else {byte(n==1?0x80:0x81);modrm(3,group,dest);}
                    if(n==1)byte(static_cast<unsigned>(bits));
                    else if(n==2)code().u16(static_cast<std::uint16_t>(bits));
                    else code().u32(static_cast<std::uint32_t>(bits));
                }
                return dest;
            }
        }
        const bool memory_rhs=operand.kind==Slot::Value;
        const auto src=operand.kind==Slot::Register ? operand.offset : cx;
        if(!memory_rhs && operand.kind!=Slot::Register)load(cx,rhs);
        if(n==2)byte(0x66);
        rex(n==8,dest,memory_rhs?bp:src);
        byte(group*8+(n==1?2:3)); // reg, r/m
        if(memory_rhs)memory(dest,bp,operand.offset);else modrm(3,dest,src);
        return dest;
    }
    void binary_integer(const Instruction& i,bool materialize_overflow=true){
        auto ty=type(i.args[0]);auto n=width(ty);
        const bool checked=i.op==Op::CheckedAdd||i.op==Op::CheckedSub||i.op==Op::CheckedMul;
        int dest=std::max(ax,assigned_register(i.result));
        if(i.op==Op::SDiv||i.op==Op::SRem||i.op==Op::UDiv||i.op==Op::URem){
            bool sign=i.op==Op::SDiv||i.op==Op::SRem;
            const auto& divisor=slots[i.args[1]];
            const auto mask=n==8 ? UINT64_MAX : (std::uint64_t{1}<<(n*8))-1;
            const auto value=divisor.bits&mask;
            if(divisor.kind==Slot::Constant && std::has_single_bit(value) && (!sign || value<=(mask>>1))){
                const bool remainder=i.op==Op::SRem || i.op==Op::URem;
                if(sign)dest=ax; // CQO reads RAX.
                if(sign || n<4 || assigned_register(i.args[0])!=dest)load(dest,i.args[0],sign);
                if(value==1){
                    if(remainder){rex(false,dest,dest);byte(0x31);modrm(3,dest,dest);}
                }else{
                    const auto shift=std::countr_zero(value);
                    if(sign){
                        // Bias negative dividends by divisor-1 for truncation toward zero.
                        byte(0x48);byte(0x99); // cqo
                        byte(0x48);byte(0xc1);byte(0xea);byte(64-shift); // shr rdx
                        byte(0x48);byte(0x01);byte(0xd0); // add rax,rdx
                    }
                    if(remainder){
                        if(value-1<=INT32_MAX){
                            rex(n==8,0,dest);
                            if(dest==ax)byte(0x25);else {byte(0x81);modrm(3,4,dest);}
                            code().u32(static_cast<std::uint32_t>(value-1));
                        }else{
                            immediate(cx,value-1);rex(true,cx,dest);byte(0x21);modrm(3,cx,dest);
                        }
                        if(sign){byte(0x48);byte(0x29);byte(0xd0);} // sub rax,rdx
                    }else{
                        rex(sign || n==8,0,dest);byte(0xc1);modrm(3,sign?7:5,dest);byte(shift);
                    }
                }
                save(i.result,dest);return;
            }
            load(ax,i.args[0],sign);load(cx,i.args[1],sign);
            if(sign){byte(0x48);byte(0x99);}else{byte(0x31);byte(0xd2);}byte(0x48);byte(0xf7);byte(sign?0xf9:0xf1);
            if(i.op==Op::SRem||i.op==Op::URem)move(ax,dx);save(i.result);return;
        }
        switch(i.op){
        case Op::Add:case Op::CheckedAdd:dest=alu(0,i.args[0],i.args[1],dest);break;
        case Op::Sub:case Op::CheckedSub:dest=alu(5,i.args[0],i.args[1],dest);break;
        case Op::Mul:case Op::CheckedMul:
            dest=ax;
            load(ax,i.args[0]);load(cx,i.args[1]);
            if(n==2)byte(0x66);rex(n==8,cx,ax);
            if(n<4){
                // MUL/IMUL writes the double-width product into AX or DX:AX.
                // CF and OF report unsigned or signed narrowing respectively.
                byte(n==1?0xf6:0xf7);byte(checked&&i.text=="s"?0xe9:0xe1);
            }else if(checked&&i.text=="u"){byte(0xf7);byte(0xe1);}
            else{byte(0x0f);byte(0xaf);byte(0xc1);}break;
        case Op::And:dest=alu(4,i.args[0],i.args[1],dest);break;
        case Op::Or:dest=alu(1,i.args[0],i.args[1],dest);break;
        case Op::Xor:dest=alu(6,i.args[0],i.args[1],dest);break;
        case Op::Shl:case Op::LShr:case Op::AShr:{
            const auto& count=slots[i.args[1]];
            if(count.kind!=Slot::Constant)load(cx,i.args[1]);
            if(assigned_register(i.args[0])!=dest)load(dest,i.args[0]);
            if(n==2)byte(0x66);rex(n==8,0,dest);
            byte((count.kind==Slot::Constant?0xc0:0xd2)+(n!=1));
            modrm(3,i.op==Op::Shl?4:i.op==Op::LShr?5:7,dest);
            if(count.kind==Slot::Constant)byte(static_cast<unsigned>(count.bits));
            break;}
        default:throw std::runtime_error("unexpected integer operation");
        }
        // MOV does not change flags; capture arithmetic overflow before any ALU.
        if(checked && materialize_overflow && uses[i.overflow]){setcc(i.text=="s"?0x90:0x92,cx);save(i.overflow,cx);}save(i.result,dest);
    }
    void fp_binary(const Instruction& i){
        fp_load(0,i.args[0]);byte(type(i.result)==Type::F32?0xf3:0xf2);byte(0x0f);
        byte(i.op==Op::FAdd?0x58:i.op==Op::FSub?0x5c:i.op==Op::FMul?0x59:0x5e);memory(0,bp,home(i.args[1]));fp_save(i.result);
    }
    unsigned integer_compare(const Instruction& i){
        const auto& p=i.text;
        alu(7,i.args[0],i.args[1],std::max(ax,assigned_register(i.args[0])));
        const unsigned cc=p=="eq"?0x94:p=="ne"?0x95:p=="slt"?0x9c:p=="sle"?0x9e:p=="sgt"?0x9f:p=="sge"?0x9d:p=="ult"?0x92:p=="ule"?0x96:p=="ugt"?0x97:p=="uge"?0x93:0;
        if(!cc)throw std::runtime_error("unsupported native integer predicate: "+p);
        return cc;
    }
    void compare(const Instruction& i){
        bool fp=floating(type(i.args[0]));const auto& p=i.text;
        if(fp){fp_load(0,i.args[0]);if(type(i.args[0])==Type::F64)byte(0x66);byte(0x0f);byte(0x2e);memory(0,bp,home(i.args[1]));
            unsigned cc=p=="oeq"?0x94:p=="une"||p=="one"?0x95:p=="olt"?0x92:p=="ole"?0x96:p=="ogt"?0x97:p=="oge"?0x93:0;
            if(!cc)throw std::runtime_error("unsupported native float predicate: "+p);
            // SETcc and MOVZX leave the floating-point comparison flags intact.
            setcc(cc,ax);setcc(p=="une"?0x9a:0x9b,cx);byte(p=="une"?0x08:0x20);byte(0xc8);
        }else setcc(integer_compare(i),ax);
        save(i.result);
    }
    void cast(const Instruction& i){
        auto from=type(i.args[0]),to=type(i.result);
        if(i.text=="fpext"||i.text=="fptrunc") {fp_load(0,i.args[0]);byte(from==Type::F32?0xf3:0xf2);byte(0x0f);byte(0x5a);byte(0xc0);fp_save(i.result);return;}
        if (i.text=="fptosi" || i.text=="fptoui") {
            fp_load(0,i.args[0]);
            const unsigned prefix = from==Type::F32 ? 0xf3 : 0xf2;
            auto truncate = [&]{byte(prefix);byte(0x48);byte(0x0f);byte(0x2c);byte(0xc0);}; // cvttss2si/cvttsd2si rax,xmm0
            truncate();
            if (i.text=="fptoui" && to==Type::I64) {
                // For checked inputs in [2^63,2^64), signed CVTT returns INT64_MIN.
                byte(0x48);byte(0x85);byte(0xc0);byte(0x0f);byte(0x89);
                const auto done=code().size();code().u32(0);
                immediate(cx,from==Type::F32 ? 0x5f000000ull : 0x43e0000000000000ull);
                byte(0x66);byte(0x48);byte(0x0f);byte(0x6e);byte(0xc9); // movq xmm1,rcx
                byte(prefix);byte(0x0f);byte(0x5c);byte(0xc1);          // subtract exactly 2^63
                truncate();
                byte(0x48);byte(0x0f);byte(0xba);byte(0xe8);byte(63); // bts rax,63
                code().patch(done,code().size()-done-4,4);
            }
            save(i.result);return;
        }
        if(i.text=="sitofp"||i.text=="uitofp"){
            load(ax,i.args[0],i.text=="sitofp");
            auto convert=[&]{byte(to==Type::F32?0xf3:0xf2);byte(0x48);byte(0x0f);byte(0x2a);byte(0xc0);};
            if(i.text=="uitofp"&&width(from)==8){
                // For values outside signed i64, round((x>>1)|(x&1))*2. This
                // preserves the low sticky bit and the normal IEEE rounding.
                byte(0x48);byte(0x85);byte(0xc0);byte(0x0f);byte(0x89);auto positive=code().size();code().u32(0);
                move(cx,ax);byte(0x48);byte(0xd1);byte(0xe8);byte(0x48);byte(0x83);byte(0xe1);byte(1);byte(0x48);byte(0x09);byte(0xc8);convert();
                byte(to==Type::F32?0xf3:0xf2);byte(0x0f);byte(0x58);byte(0xc0);byte(0xe9);auto done=code().size();code().u32(0);
                code().patch(positive,code().size()-positive-4,4);convert();code().patch(done,code().size()-done-4,4);
            }else convert();fp_save(i.result);return;
        }
        if(i.text=="sext"){load(ax,i.args[0],true);save(i.result);return;}
        if(i.text=="zext"||i.text=="trunc"||i.text=="bitcast"||i.text=="ptrtoint"||i.text=="inttoptr") {load(ax,i.args[0]);save(i.result);return;}
        throw std::runtime_error("unsupported native cast: "+i.text);
    }
    void call(const Instruction& i){
        auto entry=externals.find(i.text);
        auto sign=[&](std::size_t n){return entry!=externals.end() && entry->second->signed_argument(n);};
        std::size_t begin=i.op==Op::CallIndirect?1:0;std::vector<Type> types;
        for(std::size_t j=begin;j<i.args.size();++j)types.push_back(type(i.args[j]));std::size_t stack=0;auto places=arguments(types,stack,windows_abi);
        // Stack arguments first: loading them must not overwrite argument registers.
        for(std::size_t j=0;j<places.size();++j)if(places[j].reg<0){load(ax,i.args[j+begin]);store_memory(sp,static_cast<std::int32_t>(places[j].stack),ax,8);}
        for(std::size_t j=0;j<places.size();++j)if(places[j].reg>=0){if(places[j].fp)fp_load(places[j].reg,i.args[j+begin]);else load(places[j].reg,i.args[j+begin],sign(j));}
        if(i.op==Op::CallIndirect){load(r11,i.args[0]);byte(0x41);byte(0xff);byte(0xd3);}
        else if(externals.contains(i.text)){byte(0xff);byte(0x15);relative(imported(i.text));}
        else{byte(0xe8);relative(i.text,true);}
        if(i.result){if(floating(type(i.result)))fp_save(i.result);else save(i.result);}
    }
    Bytes windows_prologue(std::size_t frame,std::size_t start,const std::vector<std::int32_t>& saved) {
        // RBP is a regular saved register with a copy of pre-allocation RSP.
        // RSP stays fixed in the body, so Win64 can unwind using RSP alone.
        // Probe large frames without changing it until the final allocation.
        if(frame>=4096) {
            move(r10,sp);immediate(r11,frame/4096);
            const auto loop=code().size();
            byte(0x49);byte(0x81);byte(0xea);code().u32(4096); // sub r10,4096
            byte(0x49);byte(0x85);byte(0x02);                 // test [r10],rax
            byte(0x49);byte(0xff);byte(0xcb);                 // dec r11
            byte(0x75);byte(static_cast<std::uint8_t>(loop-(code().size()+1)));
            if(frame%4096) {
                byte(0x49);byte(0x81);byte(0xea);code().u32(static_cast<std::uint32_t>(frame%4096));
                byte(0x49);byte(0x85);byte(0x02);
            }
        }
        byte(0x48);byte(0x81);byte(0xec);code().u32(static_cast<std::uint32_t>(frame));
        const auto allocated=static_cast<std::uint8_t>(code().size()-start);
        std::vector<std::uint8_t> save_ends;
        for(unsigned n=0;n<saved.size();++n){
            store_memory(bp,saved[n],12+n,8);
            save_ends.push_back(static_cast<std::uint8_t>(code().size()-start));
        }
        const auto end=static_cast<std::uint8_t>(code().size()-start);
        Bytes codes;
        // UWOP_SAVE_NONVOL offsets are relative to RSP after allocation.
        // Win64 expects unwind codes in descending instruction order.
        for(auto n=saved.size();n-->0;){
            const auto displacement=static_cast<std::uint32_t>(static_cast<std::int64_t>(frame)+saved[n]);
            codes.u8(save_ends[n]);
            if(displacement/8<=UINT16_MAX){
                codes.u8(static_cast<std::uint8_t>(((12+n)<<4)|4));
                codes.u16(static_cast<std::uint16_t>(displacement/8));
            }else{
                codes.u8(static_cast<std::uint8_t>(((12+n)<<4)|5));codes.u32(displacement);
            }
        }
        codes.u8(allocated);
        if(frame<=128) { // UWOP_ALLOC_SMALL, 8..128 bytes
            codes.u8(static_cast<std::uint8_t>(((frame/8-1)<<4)|2));
        }else if(frame/8<=65535) { // UWOP_ALLOC_LARGE, OpInfo 0
            codes.u8(1);codes.u16(static_cast<std::uint16_t>(frame/8));
        }else { // UWOP_ALLOC_LARGE, OpInfo 1
            codes.u8(0x11);codes.u32(static_cast<std::uint32_t>(frame));
        }
        codes.u8(1);codes.u8(0x50); // push rbp completed at byte 1
        Bytes info;
        info.u8(1);info.u8(end);info.u8(static_cast<std::uint8_t>(codes.size()/2));info.u8(0);
        info.insert(info.end(),codes.begin(),codes.end());info.align(4);
        return info;
    }
    struct IndexedAddress { Reg base=0,index=0; int shift=0; bool sign=false; };
    // Inside a trace each successive block has exactly one incoming edge.
    // Values can stay in registers when a checked operation branches away to
    // a failure block. A join or a loop header starts a new trace.
    static std::vector<std::vector<Label>> traces(const Function& fn,const std::vector<Label>& order) {
        std::vector<unsigned> incoming(fn.blocks.size());
        for(const auto& block:fn.blocks){
            const auto& end=block.code.back();
            if(end.op==Op::Jump || end.op==Op::Branch)++incoming[end.yes];
            if(end.op==Op::Branch)++incoming[end.no];
        }
        std::vector<std::vector<Label>> result;
        const Instruction* previous=nullptr;
        for(auto b:order){
            const bool fallthrough=previous &&
                (((previous->op==Op::Jump || previous->op==Op::Branch) && previous->yes==b) ||
                 (previous->op==Op::Branch && previous->no==b));
            if(!fallthrough || incoming[b]!=1)result.emplace_back();
            result.back().push_back(b);
            previous=&fn.blocks[b].code.back();
        }
        return result;
    }

    static std::vector<Label> block_order(const Function& fn) {
        std::vector<unsigned> cost;
        for(const auto& block:fn.blocks){
            const bool calls=std::any_of(block.code.begin(),block.code.end(),
                [](const auto& i){return i.op==Op::Call || i.op==Op::CallIndirect;});
            cost.push_back(block.cold?2:calls?1:0);
        }
        std::vector<bool> placed(fn.blocks.size());
        std::vector<Label> order;
        for(Label start=0;start<fn.blocks.size();++start){
            auto b=start;
            while(!placed[b]){
                placed[b]=true;
                order.push_back(b);
                const auto& end=fn.blocks[b].code.back();
                if(end.op==Op::Jump)b=end.yes;
                else if(end.op==Op::Branch){
                    // Keep the call-free continuation of a checked operation
                    // adjacent. Break ties in favor of the original fallthrough.
                    auto first=end.yes,second=end.no;
                    if(cost[second]<cost[first] || (cost[first]==cost[second] && second==b+1))
                        std::swap(first,second);
                    b=placed[first]?second:first;
                }else break;
            }
        }
        return order;
    }

    // Only forward complete scalar stores into loads from private, unaliased
    // stack objects. An address escape, mixed type or partial access rules out
    // the entire object. A local with a remaining load keeps its memory writes.
    void forward_locals(const Function& fn,const std::vector<std::vector<Label>>& paths,
                        std::vector<Reg>& aliases,std::vector<bool>& folded,std::vector<bool>& unread,
                        std::vector<unsigned>& sizes) {
        const auto count=fn.registers.size();
        std::vector<Type> types(count,Type::Void);
        for(const auto& b:fn.blocks)for(const auto& i:b.code)
            if(i.op==Op::Alloca && i.immediate<=8)sizes[i.result]=static_cast<unsigned>(i.immediate);
        for(const auto& b:fn.blocks)for(const auto& i:b.code)for(std::size_t n=0;n<i.args.size();++n){
            const auto ptr=i.args[n];
            if(!sizes[ptr])continue;
            if(n==0 && i.op==Op::Zero && i.immediate==sizes[ptr])continue;
            if(n!=0 || (i.op!=Op::Load && i.op!=Op::Store)){sizes[ptr]=0;continue;}
            const auto t=type(i.op==Op::Load?i.result:i.args[1]);
            if(floating(t) || width(t)!=sizes[ptr] || (types[ptr]!=Type::Void && types[ptr]!=t))sizes[ptr]=0;
            types[ptr]=t;
        }
        for(std::size_t r=0;r<count;++r)unread[r]=sizes[r]!=0;
        std::vector<Reg> stored(count);
        std::vector<Label> scope(count,static_cast<Label>(-1));
        for(const auto& path:paths)for(auto b:path)for(const auto& i:fn.blocks[b].code){
            if(i.args.empty() || !sizes[i.args[0]])continue;
            const auto ptr=i.args[0];
            if(i.op==Op::Zero){stored[ptr]=0;}
            else if(i.op==Op::Store){stored[ptr]=i.args[1];}
            else if(scope[ptr]==path.front() && stored[ptr]){
                aliases[i.result]=stored[ptr];
                folded[i.result]=true;
            }else if(!uses[i.result]){
                folded[i.result]=true;
                continue;
            }else{
                unread[ptr]=false;
                stored[ptr]=i.result;
            }
            scope[ptr]=path.front();
        }
        for(Reg r=1;r<count;++r)if(aliases[r]){
            auto source=aliases[r];
            while(aliases[source])source=aliases[source];
            aliases[r]=source;
            uses[source]+=uses[r];
        }
    }

    // Blocks left after pruning sources and sinks are in a cycle or connect
    // two cycles. Rank the private full-width scalar locals accessed there.
    // Four nonvolatile registers keep loop-carried values across latches,
    // cold exits and calls, without pinning any of the encoder's scratch GPRs.
    unsigned loop_local_registers(const Function& fn,const std::vector<unsigned>& sizes,
                                  const std::vector<bool>& folded,const std::vector<bool>& unread,
                                  std::vector<int>& local_regs) {
        std::vector<std::vector<Label>> predecessors(fn.blocks.size());
        std::vector<unsigned> outgoing(fn.blocks.size()),incoming(fn.blocks.size());
        for(Label b=0;b<fn.blocks.size();++b){
            const auto& term=fn.blocks[b].code.back();
            auto edge=[&](Label to){predecessors[to].push_back(b);++incoming[to];++outgoing[b];};
            if(term.op==Op::Jump || term.op==Op::Branch)edge(term.yes);
            if(term.op==Op::Branch)edge(term.no);
        }
        std::vector<Label> pending;
        std::vector<bool> pruned(fn.blocks.size());
        auto prune=[&](Label b){
            if(!pruned[b] && (!incoming[b] || !outgoing[b])){pruned[b]=true;pending.push_back(b);}
        };
        for(Label b=0;b<fn.blocks.size();++b)prune(b);
        while(!pending.empty()){
            const auto b=pending.back();pending.pop_back();
            for(auto from:predecessors[b]){--outgoing[from];prune(from);}
            const auto& term=fn.blocks[b].code.back();
            auto remove=[&](Label to){--incoming[to];prune(to);};
            if(term.op==Op::Jump || term.op==Op::Branch)remove(term.yes);
            if(term.op==Op::Branch)remove(term.no);
        }
        std::vector<unsigned> weight(sizes.size());
        for(Label b=0;b<fn.blocks.size();++b)if(!pruned[b]){
            for(const auto& i:fn.blocks[b].code){
                if(i.op!=Op::Load && i.op!=Op::Store)continue;
                const auto ptr=i.args[0];
                if(sizes[ptr] && !unread[ptr] && !folded[i.result])++weight[ptr];
            }
        }
        unsigned assigned=0;
        for(;assigned<4;++assigned){
            const auto best=std::max_element(weight.begin(),weight.end());
            if(!*best)break;
            local_regs[best-weight.begin()]=12+assigned;
            *best=0;
        }
        return assigned;
    }

    void allocate_temporaries(const Function& fn,const std::vector<std::vector<Label>>& paths,
                              const std::vector<IndexedAddress>& indexed,const std::vector<bool>& folded,
                              const std::vector<Reg>& aliases,const std::vector<bool>& unread,
                              const std::vector<int>& local_regs) {
        struct Lifetime { std::size_t definition=0, last=0, scope=0; Reg private_slot=0; };
        std::vector<std::size_t> last_store(slots.size());
        std::vector<Lifetime> lives(slots.size());
        std::vector<Reg> definitions;
        std::size_t scope=0,position=0;
        auto use=[&](Reg r){
            auto& live=lives[aliases[r]?aliases[r]:r];
            if(!live.scope)live.scope=scope;
            else if(live.scope!=scope)live.scope=SIZE_MAX;
            live.last=position;
            // A load is a snapshot. Borrow the local's register only when every
            // use precedes its next write on the same single-entry trace.
            if(live.private_slot && last_store[live.private_slot]>live.definition)live.private_slot=0;
        };
        for(const auto& path:paths){
            ++scope;
            for(auto b:path)for(const auto& i:fn.blocks[b].code){
                if((i.result && folded[i.result]) ||
                    ((i.op==Op::Zero || i.op==Op::Store) && unread[i.args.front()]))continue;
                // Calls consume argument registers while marshalling. Copy/zero
                // loops and indirect calls have additional fixed scratch registers.
                const bool clobbers=i.op==Op::Call || i.op==Op::CallIndirect || i.op==Op::Zero || i.op==Op::CopyElement;
                if(clobbers)++scope;
                ++position;
                for(auto r:i.args)use(r);
                const Reg addr=i.op==Op::Offset ? i.result :
                    (i.op==Op::Load || i.op==Op::Store) && folded[i.args[0]] ? i.args[0] : 0;
                if(addr && indexed[addr].base){
                    use(indexed[addr].base);
                    use(indexed[addr].index);
                }
                if(i.result && slots[i.result].kind==Slot::Value && !floating(type(i.result)) && !clobbers){
                    auto& live=lives[i.result];
                    live.definition=position;
                    if(i.op==Op::Load && local_regs[i.args[0]]>=0)live.private_slot=i.args[0];
                    live.scope=live.scope && live.scope!=scope ? SIZE_MAX : scope;
                    definitions.push_back(i.result);
                }
                if(i.op==Op::Store || i.op==Op::Zero)last_store[i.args[0]]=position;
                if(clobbers)++scope;
            }
        }
        std::array<std::size_t,4> occupied{};
        for(auto r:definitions){
            const auto& live=lives[r];
            if(live.scope==SIZE_MAX || live.last<=live.definition)continue;
            if(live.private_slot){
                slots[r]={Slot::Register,local_regs[live.private_slot]};
                continue;
            }
            // Every encoder reads its inputs before saving the result.
            for(unsigned k=0;k<occupied.size();++k)if(occupied[k]<=live.definition){
                slots[r]={Slot::Register,static_cast<int>(r8+k)};
                occupied[k]=live.last;
                break;
            }
        }
    }
    void find_indexed_addresses(const Function& fn,std::vector<IndexedAddress>& addresses,std::vector<bool>& folded) {
        std::vector<const Instruction*> definitions(fn.registers.size());
        for(const auto& block:fn.blocks){
            for(const auto& i:block.code){
                if(i.result)definitions[i.result]=&i;
                if(i.op==Op::Load || i.op==Op::Store){
                    const Reg ptr=i.args[0];
                    if(definitions[ptr] && addresses[ptr].base && uses[ptr]==1)folded[ptr]=true;
                    continue;
                }
                if(i.op!=Op::Offset || i.args.size()!=2)continue;
                Reg index=i.args[1];
                if(type(index)!=Type::I64)continue;
                auto& address=addresses[i.result];
                address.base=i.args[0];
                const auto* scale=definitions[index];
                if(scale && scale->op==Op::Mul && uses[index]==1){
                    const auto& factor=slots[scale->args[1]];
                    if(factor.kind==Slot::Constant && factor.bits<=8 && std::has_single_bit(factor.bits)){
                        address.shift=std::countr_zero(factor.bits);
                        folded[index]=true;
                        index=scale->args[0];
                    }
                }
                const auto* extend=definitions[index];
                if(extend && extend->op==Op::Cast && uses[index]==1 &&
                   (extend->text=="sext" || extend->text=="zext")){
                    address.sign=extend->text=="sext";
                    folded[index]=true;
                    index=extend->args[0];
                }
                address.index=index;
            }
            // Fold within a basic block so definitions and their single use
            // execute together. Checked arithmetic keeps its overflow branch.
            for(const auto& i:block.code)if(i.result)definitions[i.result]=nullptr;
        }
    }
    void function(const Function& fn){
        f=&fn;slots.assign(fn.registers.size(),{});labels.assign(fn.blocks.size(),0);jumps.clear();code().align(16,0x90);auto start=code().size();
        if(debug)debug->begin(fn,start);
        image.symbols.push_back({fn.name,1,start,0,fn.exported,true});const auto definition=image.symbols.size()-1;
        std::size_t frame=0,outgoing=windows_abi?32:0;
        uses.assign(fn.registers.size(),0);
        for(const auto& b:fn.blocks)for(const auto& i:b.code){
            for (auto r : i.args) ++uses[r];
            if(i.op==Op::Alloca){
                if(i.immediate>0x3fffffff || frame+i.immediate>0x3fffffff)throw std::runtime_error("native stack frame exceeds supported size");
                frame=aligned(frame+static_cast<std::size_t>(i.immediate),8);
                slots[i.result]={Slot::LocalAddress,-static_cast<std::int32_t>(frame)};
            } else if(i.op==Op::Constant && !floating(type(i.result))) {
                slots[i.result]={Slot::Constant,0,i.immediate};
            }
            if(i.op==Op::Call||i.op==Op::CallIndirect){std::vector<Type> types;for(std::size_t j=i.op==Op::Call?0:1;j<i.args.size();++j)types.push_back(type(i.args[j]));std::size_t n=0;(void)arguments(types,n,windows_abi);outgoing=std::max(outgoing,n);}
        }
        std::vector<IndexedAddress> indexed(fn.registers.size());
        std::vector<bool> folded(fn.registers.size());
        find_indexed_addresses(fn,indexed,folded);
        // Field addresses of stack values can use the same frame-relative addressing as the local itself.
        for (const auto& block : fn.blocks) for (const auto& i : block.code) {
            if (i.op != Op::Offset || i.args.size() != 1 || i.immediate > INT32_MAX) continue;
            const auto& base = slots[i.args[0]];
            if (base.kind != Slot::LocalAddress) continue;
            const auto displacement = static_cast<std::int64_t>(base.offset) + static_cast<std::int64_t>(i.immediate);
            if (displacement <= INT32_MAX) slots[i.result] = {Slot::LocalAddress,static_cast<std::int32_t>(displacement)};
        }
        const auto order=block_order(fn);
        const auto paths=traces(fn,order);
        std::vector<Reg> aliases(slots.size());
        std::vector<bool> unread(slots.size());
        std::vector<unsigned> private_sizes(slots.size());
        std::vector<int> local_regs(slots.size(),-1);
        forward_locals(fn,paths,aliases,folded,unread,private_sizes);
        const auto local_count=loop_local_registers(fn,private_sizes,folded,unread,local_regs);
        allocate_temporaries(fn,paths,indexed,folded,aliases,unread,local_regs);
        for (std::size_t r=1;r<slots.size();++r) {
            if (slots[r].kind!=Slot::Value || !uses[r] || folded[r]) continue;
            frame+=8;
            if(frame>std::numeric_limits<std::int32_t>::max())throw std::runtime_error("native frame too large");
            slots[r].offset=-static_cast<std::int32_t>(frame);
        }
        for(Reg r=1;r<slots.size();++r)if(aliases[r])slots[r]=slots[aliases[r]];
        std::vector<std::int32_t> saved;
        for(unsigned n=0;n<local_count;++n){
            frame+=8;
            if(frame>INT32_MAX)throw std::runtime_error("native frame too large");
            saved.push_back(-static_cast<std::int32_t>(frame));
        }
        frame=aligned(frame+outgoing,16);
        if(frame>static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()))throw std::runtime_error("native frame too large");
        byte(0x55);byte(0x48);byte(0x89);byte(0xe5);
        Bytes unwind;
        if(windows_abi)unwind=windows_prologue(frame,start,saved);
        else {
            std::size_t remaining=frame;
            while(remaining>=4096){byte(0x48);byte(0x81);byte(0xec);code().u32(4096);byte(0x48);byte(0x85);byte(0x04);byte(0x24);remaining-=4096;}
            if(remaining){byte(0x48);byte(0x81);byte(0xec);code().u32(static_cast<std::uint32_t>(remaining));}
            for(unsigned n=0;n<saved.size();++n)store_memory(bp,saved[n],12+n,8);
        }
        std::size_t args_stack=0;auto incoming=arguments(fn.parameters,args_stack,windows_abi);
        // Save register arguments before using RAX to copy incoming stack slots.
        for(std::size_t j=0;j<incoming.size();++j)if(incoming[j].reg>=0){auto reg=static_cast<Reg>(j+1);if(incoming[j].fp)fp_save(reg,incoming[j].reg);else save(reg,incoming[j].reg);}
        for(std::size_t j=0;j<incoming.size();++j)if(incoming[j].reg<0){load_memory(ax,bp,static_cast<std::int32_t>(16+incoming[j].stack),width(fn.parameters[j]));save(static_cast<Reg>(j+1));}
        for(std::size_t j=0;j<order.size();++j){
            const auto b=order[j];
            const auto next=j+1<order.size()?order[j+1]:static_cast<Label>(-1);
            labels[b]=code().size();
            const auto& instructions=fn.blocks[b].code;
            unsigned branch_cc=0;
            const Instruction* bool_compare=nullptr;
            const Instruction* bool_cast=nullptr;
            if(instructions.size()>=3 && instructions.back().op==Op::Branch){
                const auto& cast=instructions[instructions.size()-2];
                const auto& compare=instructions[instructions.size()-3];
                // Comparisons produce canonical 0/1. Narrowing that result to
                // a language bool leaves the branch condition unchanged.
                if(cast.op==Op::Cast && cast.text=="trunc" && type(cast.result)==Type::I8 &&
                   cast.result==instructions.back().args[0] && uses[cast.result]==1 &&
                   compare.op==Op::Compare && compare.result==cast.args[0] && uses[compare.result]==1 &&
                   !floating(type(compare.args[0]))){
                    bool_compare=&compare;bool_cast=&cast;
                }
            }
            for(const auto& i:instructions){
            if(debug)debug->position(i.at,code().size());
            if(i.result && folded[i.result])continue;
            if((i.op==Op::Zero || i.op==Op::Store) && unread[i.args.front()])continue;
            if(&i==bool_compare){branch_cc=integer_compare(i)-0x10;continue;}
            if(&i==bool_cast)continue;
            // Both the overflow and comparison flags are live across MOV.
            // Fuse only an adjacent, single-use condition in this basic block.
            if (instructions.size()>=2 && &i==&instructions[instructions.size()-2] &&
                instructions.back().op==Op::Branch) {
                const auto condition=instructions.back().args[0];
                if (uses[condition]==1 && i.overflow==condition) {
                    binary_integer(i,false);
                    branch_cc=i.text=="s" ? 0x80 : 0x82;
                    continue;
                }
                if (uses[condition]==1 && i.result==condition && i.op==Op::Compare && !floating(type(i.args[0]))) {
                    branch_cc=integer_compare(i)-0x10; // SETcc -> Jcc
                    continue;
                }
            }
            switch(i.op){
            case Op::Constant:if(slots[i.result].kind==Slot::Value){immediate(ax,i.immediate);save(i.result);}break;
            case Op::Address:address(ax,i.text);save(i.result);break;
            case Op::Alloca:break;
            case Op::Offset:
                if (slots[i.result].kind == Slot::LocalAddress) break;
                if(const auto& address=indexed[i.result];address.base){
                    load(ax,address.base);load(dx,address.index,address.sign);
                    rex(true);byte(0x8d);memory(ax,ax,0,address.shift);
                    save(i.result);break;
                }
                load(ax,i.args[0]);
                if (i.args.size() == 1 && i.immediate <= INT32_MAX) {
                    lea(ax,ax,static_cast<std::int32_t>(i.immediate));
                } else {
                    if (i.args.size()>1) load(cx,i.args[1]); else immediate(cx,i.immediate);
                    byte(0x48);byte(0x01);byte(0xc8);
                }
                save(i.result);break;
            case Op::AtomicLoad:
                load(cx,i.args[0]);load_memory(ax,cx,0,8);save(i.result);break;
            case Op::AtomicExchange:
                load(cx,i.args[0]);load(ax,i.args[1]);
                byte(0x48);byte(0x87);memory(ax,cx,0);save(i.result);break;
            case Op::AtomicAdd:
                load(cx,i.args[0]);load(ax,i.args[1]);
                byte(0xf0);byte(0x48);byte(0x0f);byte(0xc1);memory(ax,cx,0);save(i.result);break;
            case Op::AtomicCompareExchange:
                load(cx,i.args[0]);load(ax,i.args[1]);load(dx,i.args[2]);
                byte(0xf0);byte(0x48);byte(0x0f);byte(0xb1);memory(dx,cx,0);save(i.result);break;
            case Op::Load:case Op::Store:{
                if(const auto local=local_regs[i.args[0]];local>=0){
                    if(i.op==Op::Load)save(i.result,local);
                    else load(local,i.args[1]);
                    break;
                }
                const auto& address=indexed[i.args[0]];
                const bool scaled=address.base && folded[i.args[0]];
                const auto& ptr=slots[i.args[0]];
                int base=ax,scale=-1;
                std::int32_t displacement=0;
                if(scaled){
                    base=std::max(ax,assigned_register(address.base));
                    if(base==ax)load(ax,address.base);
                    load(dx,address.index,address.sign);
                    scale=address.shift;
                }else if(ptr.kind==Slot::LocalAddress){
                    base=bp;displacement=ptr.offset;
                }else{
                    base=std::max(ax,assigned_register(i.args[0]));
                    if(base==ax)load(ax,i.args[0]);
                }
                if(i.op==Op::Load){
                    const auto dst=std::max(ax,assigned_register(i.result));
                    load_memory(dst,base,displacement,width(type(i.result)),false,scale);
                    save(i.result,dst);
                }else{
                    auto src=assigned_register(i.args[1]);
                    if(src<0){src=cx;load(src,i.args[1]);}
                    store_memory(base,displacement,src,width(type(i.args[1])),scale);
                }
                break;
            }
            case Op::CopyElement:{
                load(r10,i.args[0]);load(cx,i.args[1]);
                for (unsigned pos=0;pos<i.immediate;) {
                    const unsigned bytes=i.immediate-pos>=8 ? 8 : 1;
                    load_memory(ax,cx,pos,bytes);store_memory(r10,pos,ax,bytes);
                    pos+=bytes;
                }
                break;}
            case Op::Zero:{
                if(const auto local=local_regs[i.args[0]];local>=0){immediate(local,0);break;}
                load(r10,i.args[0]);immediate(ax,0);std::uint64_t pos=0;
                // Slots are normally small. Use a compact loop for large arrays.
                if(i.immediate>=64){immediate(cx,i.immediate/8);auto loop=code().size();store_memory(r10,0,ax,8);byte(0x49);byte(0x83);byte(0xc2);byte(8);byte(0x48);byte(0xff);byte(0xc9);byte(0x0f);byte(0x85);auto at=code().size();code().u32(static_cast<std::uint32_t>(static_cast<std::int64_t>(loop)-static_cast<std::int64_t>(at+4)));pos=i.immediate/8*8;}
                else while(pos+8<=i.immediate){store_memory(r10,static_cast<std::int32_t>(pos),ax,8);pos+=8;}
                auto tail=i.immediate>=64?0:pos;while(pos<i.immediate){store_memory(r10,static_cast<std::int32_t>(tail++),ax,1);++pos;}break;}
            case Op::Add:case Op::Sub:case Op::Mul:case Op::SDiv:case Op::UDiv:case Op::SRem:case Op::URem:case Op::And:case Op::Or:case Op::Xor:case Op::Shl:case Op::LShr:case Op::AShr:case Op::CheckedAdd:case Op::CheckedSub:case Op::CheckedMul:binary_integer(i);break;
            case Op::FAdd:case Op::FSub:case Op::FMul:case Op::FDiv:fp_binary(i);break;
            case Op::UMulHigh:
                load(ax,i.args[0]);load(cx,i.args[1]);
                byte(0x48);byte(0xf7);byte(0xe1);save(i.result,dx);break; // mul rcx -> rdx:rax
            case Op::FSqrt:
                fp_load(0,i.args[0]);byte(type(i.result)==Type::F32?0xf3:0xf2);
                byte(0x0f);byte(0x51);byte(0xc0);fp_save(i.result);break; // sqrtss/sqrtsd xmm0,xmm0
            case Op::FNeg:load(ax,i.args[0]);immediate(cx,type(i.result)==Type::F32?0x80000000ull:0x8000000000000000ull);byte(0x48);byte(0x31);byte(0xc8);save(i.result);break;
            case Op::Compare:compare(i);break;
            case Op::Select:
                compare_zero(i.args[0]);load(cx,i.args[1]);load(ax,i.args[2]);
                rex(true,ax,cx);byte(0x0f);byte(0x45);modrm(3,ax,cx); // cmovne rax,rcx
                save(i.result);break;
            case Op::Cast:cast(i);break;
            case Op::Call:case Op::CallIndirect:call(i);break;
            case Op::Jump:if(i.yes!=next)branch(i.yes);break;
            case Op::Branch:
                if (!branch_cc) {compare_zero(i.args[0]);branch_cc=0x85;}
                if(i.yes==next)branch(i.no,branch_cc^1);
                else {branch(i.yes,branch_cc);if(i.no!=next)branch(i.no);}
                break;
            case Op::Return:
                if(!i.args.empty()){if(floating(type(i.args[0])))fp_load(0,i.args[0]);else load(ax,i.args[0]);}
                for(unsigned n=0;n<saved.size();++n)load_memory(12+n,bp,saved[n],8);
                // Windows identifies epilogues by their legal opcode sequence.
                if(windows_abi){byte(0x48);byte(0x81);byte(0xc4);code().u32(static_cast<std::uint32_t>(frame));byte(0x5d);}
                else byte(0xc9);
                byte(0xc3);break;
            }
        }}
        for(const auto& [at,label]:jumps){auto delta=static_cast<std::int64_t>(labels.at(label))-static_cast<std::int64_t>(at+4);if(delta<std::numeric_limits<std::int32_t>::min()||delta>std::numeric_limits<std::int32_t>::max())throw std::runtime_error("native branch exceeds 2 GiB");code().patch(at,static_cast<std::uint64_t>(delta),4);}
        image.symbols[definition].size=code().size()-start;
        if(windows_abi)image.unwind.push_back({start,code().size(),std::move(unwind)});
        if(debug)debug->end(code().size());
    }
public:
    Encoder(const Module& m,X64ABI abi,DebugRecorder* positions,bool elf_exports):module(m),windows_abi(abi==X64ABI::Windows),debug(positions){
        if(elf_exports)for(const auto& fn:m.functions)if(fn.exported)exported_addresses.insert(fn.name);
    }
    Image run(){verify(module);
        for(const auto& e:module.externals){externals.emplace(e.name,&e);image.symbols.push_back({e.name,0,0,0,true,true});}
        for(const auto& g:module.globals){image.data.align(g.alignment);auto at=image.data.size();image.symbols.push_back({g.name,2,at,g.bytes.size(),false,false});image.data.insert(image.data.end(),g.bytes.begin(),g.bytes.end());for(const auto& r:g.relocations)image.fixups.push_back({2,at+r.offset,RelocKind::Absolute64,r.symbol,r.addend});}
        for(const auto& fn:module.functions)function(fn);return std::move(image);
    }
};
struct LinkTargets {
    struct Address { unsigned section; std::uintptr_t value; };
    std::unordered_map<std::string,Address> names;
    std::vector<Address> relocations;
    std::unordered_map<std::string,std::vector<std::size_t>> callers;

    LinkTargets(const Image& image,const std::vector<Symbol>& externals) {
        names.reserve(externals.size()+image.symbols.size());
        for(const auto& s:externals) names[s.name]={0,reinterpret_cast<std::uintptr_t>(s.address)};
        for(const auto& s:image.symbols) if(s.section) names[s.name]={s.section,static_cast<std::uintptr_t>(s.offset)};
        for(const auto& s:image.symbols) if(s.function && s.section==1) callers.try_emplace(s.name);
        relocations.reserve(image.fixups.size());
        for(const auto& fixup:image.fixups) {
            auto found=names.find(fixup.symbol);
            if(found==names.end()) throw std::runtime_error("unresolved JIT symbol: "+fixup.symbol);
            if(auto it=callers.find(fixup.symbol);it!=callers.end()) it->second.push_back(relocations.size());
            relocations.push_back(found->second);
        }
    }
};
class FastImage final : public JitImage {
    void* base=nullptr;std::size_t bytes=0;
#if defined(__APPLE__) && defined(__aarch64__)
    apple_jit::Pool* pool=nullptr;
    apple_jit::Block block{};
#endif
#ifdef BOLT_USE_WINDOWS_UNWIND
    std::vector<RUNTIME_FUNCTION> unwind;
    bool unwind_registered=false;
#endif
    std::shared_ptr<const LinkTargets> targets;
    std::unique_ptr<JitImage> methods;
    std::uintptr_t text_address=0,data_address=0;
    std::uintptr_t resolve(LinkTargets::Address a) const {
        return a.value+(a.section==1?text_address:a.section==2?data_address:0);
    }
public:
    FastImage(const Image& image,const std::vector<Symbol>& external)
        :FastImage(image,std::make_shared<LinkTargets>(image,external)) {}
    FastImage(const Image& image,std::shared_ptr<const LinkTargets> links,const ir::Module* delta=nullptr):targets(std::move(links)){
#ifdef _WIN32
        SYSTEM_INFO info;GetSystemInfo(&info);const auto page=std::size_t(info.dwPageSize);
#else
        auto query=sysconf(_SC_PAGESIZE);if(query<=0)throw std::runtime_error("could not query native page size");const auto page=static_cast<std::size_t>(query);
#endif
        const auto text_size=aligned(std::max<std::size_t>(1,image.text.size()),page);bytes=text_size+aligned(std::max<std::size_t>(1,image.data.size()),page);
#ifdef BOLT_USE_WINDOWS_UNWIND
        const auto metadata=bytes;
        std::size_t unwind_size=0;
        for(const auto& entry:image.unwind)unwind_size+=entry.info.size();
        bytes+=aligned(unwind_size,page);
        if(bytes>std::numeric_limits<DWORD>::max())throw std::runtime_error("Windows JIT image exceeds 4 GiB");
#endif
#ifdef _WIN32
        base=VirtualAlloc(nullptr,bytes,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
        if(!base)throw std::runtime_error("VirtualAlloc failed for JIT code");
#elif defined(__APPLE__) && defined(__aarch64__)
        pool=&apple_jit::pool(page);
        block=pool->acquire(text_size,bytes-text_size);
        base=block.code;
#else
        base=mmap(nullptr,bytes,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
        if(base==MAP_FAILED){base=nullptr;throw std::runtime_error("mmap failed for JIT code");}
#endif
        try{
            auto* text=static_cast<std::uint8_t*>(base);
#if defined(__APPLE__) && defined(__aarch64__)
            auto staged=image.text;
            auto* write_text=staged.data();
            auto* data=block.data;
#else
            auto* write_text=text;
            auto* data=text+text_size;
            if(!image.text.empty())std::memcpy(text,image.text.data(),image.text.size());
#endif
            if(!image.data.empty())std::memcpy(data,image.data.data(),image.data.size());
            text_address=reinterpret_cast<std::uintptr_t>(text);
            data_address=reinterpret_cast<std::uintptr_t>(data);
            std::vector<LinkTargets::Address> redirected;
            if(delta) {
                std::vector<Symbol> imports;
                for(const auto& e:delta->externals) imports.push_back({e.name.c_str(),symbol(e.name)});
                methods=fast_jit(*delta,imports,{});
                redirected=targets->relocations;
                for(const auto& f:delta->functions) {
                    auto callers=targets->callers.find(f.name);
                    if(callers==targets->callers.end()) continue;
                    auto address=reinterpret_cast<std::uintptr_t>(methods->symbol(f.name));
                    for(auto index:callers->second) redirected[index]={0,address};
                }
            }
            const auto& relocations=delta?redirected:targets->relocations;
            for(std::size_t index=0;index<image.fixups.size();++index) {
                const auto& r=image.fixups[index];
                auto* at=(r.section==1?write_text:data)+r.offset;
                auto location=reinterpret_cast<std::uintptr_t>((r.section==1?text:data)+r.offset);
                auto target=resolve(relocations[index]);
                if(r.kind==RelocKind::Absolute64){auto value=target+static_cast<std::uint64_t>(r.addend);std::memcpy(at,&value,8);}
                else if(r.kind==RelocKind::ArmPage21 || r.kind==RelocKind::ArmLo12)
                    apply_arm_address_fixup(at,r.kind,target+static_cast<std::uintptr_t>(r.addend),location);
                else{auto delta=static_cast<std::int64_t>(target)-static_cast<std::int64_t>(location+4)+r.addend;if(delta<std::numeric_limits<std::int32_t>::min()||delta>std::numeric_limits<std::int32_t>::max())throw std::runtime_error("JIT relative address exceeds 2 GiB");auto n=static_cast<std::int32_t>(delta);std::memcpy(at,&n,4);}
            }
            // W^X: code is writable only during relocation and executable only
            // afterward. Mutable globals and import slots remain non-executable.
#ifdef _WIN32
            DWORD old=0;if(!VirtualProtect(base,text_size,PAGE_EXECUTE_READ,&old))throw std::runtime_error("VirtualProtect failed for JIT code");FlushInstructionCache(GetCurrentProcess(),base,text_size);
#ifdef BOLT_USE_WINDOWS_UNWIND
            if(!image.unwind.empty()) {
                auto next=metadata;
                unwind.reserve(image.unwind.size());
                for(const auto& entry:image.unwind) {
                    RUNTIME_FUNCTION fn{};
                    fn.BeginAddress=static_cast<DWORD>(entry.begin);
#if defined(_M_X64) || defined(__x86_64__)
                    fn.EndAddress=static_cast<DWORD>(entry.end);
#endif
                    fn.UnwindData=static_cast<DWORD>(next);
                    std::memcpy(text+next,entry.info.data(),entry.info.size());
                    unwind.push_back(fn);next+=entry.info.size();
                }
                if(!VirtualProtect(text+metadata,bytes-metadata,PAGE_READONLY,&old))
                    throw std::runtime_error("could not protect Windows unwind information");
                if(!RtlAddFunctionTable(unwind.data(),static_cast<DWORD>(unwind.size()),reinterpret_cast<DWORD64>(base)))
                    throw std::runtime_error("could not register Windows unwind information");
                unwind_registered=true;
            }
#endif
#elif defined(__APPLE__) && defined(__aarch64__)
            apple_jit::publish(block,staged);
#else
            if(mprotect(base,text_size,PROT_READ|PROT_EXEC)!=0)throw std::runtime_error("mprotect failed for JIT code");
            __builtin___clear_cache(reinterpret_cast<char*>(base),reinterpret_cast<char*>(base)+text_size);
#endif
        }catch(...){release();throw;}
    }
    void release(){if(!base)return;
#ifdef _WIN32
#ifdef BOLT_USE_WINDOWS_UNWIND
        if(unwind_registered){RtlDeleteFunctionTable(unwind.data());unwind_registered=false;}
#endif
        VirtualFree(base,0,MEM_RELEASE);
#elif defined(__APPLE__) && defined(__aarch64__)
        pool->release(block);
#else
        munmap(base,bytes);
#endif
        base=nullptr;
    }
    ~FastImage()override{release();}
    void* symbol(const std::string& name) const override {
        auto i=targets->names.find(name);
        if(i==targets->names.end())throw std::runtime_error("JIT export not found: "+name);
        return reinterpret_cast<void*>(resolve(i->second));
    }
};
Image fast_image(const ir::Module& module,const std::string& target,[[maybe_unused]] bool jit=false,[[maybe_unused]] DebugRecorder* debug=nullptr) {
#ifdef BOLT_USE_WINDOWS_ARM64_FAST
    return aarch64_image(module,ArmABI::Windows);
#elif defined(_WIN32)
    return x64_image(module,X64ABI::Windows);
#elif defined(__APPLE__)
    if(target.starts_with("arm64-"))
        return aarch64_image(module,ArmABI::Apple,jit?ArmAddressing::JitLiteral:ArmAddressing::PageRelative);
    return x64_image(module);
#else
#if defined(__linux__)
    if(target.starts_with("aarch64-"))return aarch64_image(module,ArmABI::AAPCS64,ArmAddressing::PageRelative,debug,!jit);
#endif
    return x64_image(module,X64ABI::SystemV,debug,!jit);
#endif
}
std::string checked_target(const Options& options){if(!fast_supported())throw std::runtime_error("fast backend is unavailable on this platform; use --backend llvm or cpp");if(options.release)throw std::runtime_error("fast backend is a development backend; use --backend llvm for release optimization");const auto target=aot_target(options.target);
    if(!fast_target_supported(target))throw std::runtime_error("no Fast code generator for "+target+"; use --backend llvm or cpp");
    return target;}
}
namespace detail {
Image x64_image(const ir::Module& module,X64ABI abi,DebugRecorder* debug,bool elf_exports) { return Encoder(module,abi,debug,elf_exports).run(); }
}
bool fast_supported(){
#if defined(_M_ARM64EC) || defined(__arm64ec__)
    return false;
#elif defined(BOLT_USE_WINDOWS_ARM64_FAST) || ((defined(__x86_64__) || defined(_M_X64)) && (defined(__linux__) || defined(_WIN32) || defined(__APPLE__) || defined(__FreeBSD__))) || (defined(__aarch64__) && (defined(__linux__) || defined(__APPLE__)))
    return true;
#else
    return false;
#endif
}
bool fast_target_supported(const std::string& target) {
    return fast_supported() && (target.empty() || target=="host" || target.starts_with("x86_64-") ||
           target.starts_with("aarch64-") || target.starts_with("arm64-"));
}
std::vector<std::uint8_t> fast_object(const ir::Module& module,const Options& options) {
    const auto target=checked_target(options);
#ifdef __linux__
    if(options.debug_symbols) {
        DebugRecorder positions;
        auto image=fast_image(module,target,false,&positions);
        auto sections=positions.encode();
        return elf_object(image,&sections);
    }
#endif
    auto image=fast_image(module,target);
#ifdef _WIN32
    return coff_object(image);
#elif defined(__APPLE__)
    constexpr auto version=__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__;
    constexpr auto deployment=((version/10000)<<16)|(((version/100)%100)<<8)|(version%100);
    return macho_object(image,deployment);
#else
    return elf_object(image);
#endif
}
namespace {
class RelocatableProgram final : public FastRecipe {
    Image object;
    std::shared_ptr<const LinkTargets> targets;
public:
    RelocatableProgram(Image value,const std::vector<Symbol>& symbols)
        :object(std::move(value)),targets(std::make_shared<LinkTargets>(object,symbols)) {}
    std::unique_ptr<JitImage> link() const override { return std::make_unique<FastImage>(object,targets); }
    std::unique_ptr<JitImage> link(const ir::Module& delta) const override { return std::make_unique<FastImage>(object,targets,&delta); }
};
}
std::shared_ptr<const FastRecipe> fast_recipe(const ir::Module& module,const std::vector<Symbol>& symbols,const Options& options) {
    const auto target=checked_target(options);
    if(target!=host_target())throw std::runtime_error("JIT compilation requires the host target");
    return std::make_shared<RelocatableProgram>(fast_image(module,target,true),symbols);
}
std::unique_ptr<JitImage> fast_jit(const ir::Module& module,const std::vector<Symbol>& symbols,const Options& options){
    const auto target=checked_target(options);
    if(target!=host_target())throw std::runtime_error("JIT compilation requires the host target");
    return std::make_unique<FastImage>(fast_image(module,target,true),symbols);
}
} // namespace bolt::native_backend
