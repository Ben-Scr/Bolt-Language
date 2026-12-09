#include "PortableTarget.hpp"
#include "LLVMObject.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <unordered_set>
#include <cstring>
#ifdef __FreeBSD__
#include <filesystem>
#endif
#include <mutex>
#include <stdexcept>
#include <unordered_map>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <bolt/Path.hpp>
#if defined(__x86_64__) || defined(_M_X64)
#define BOLT_WINDOWS_X64_MCJIT 1
#include "WindowsX64JitMemory.hpp"
#endif
#else
#include <dlfcn.h>
#endif

// This bridge deliberately uses only LLVM's stable C ABI, not C++ headers or a
// clang subprocess. The declarations below are the small ABI subset we consume.
// Reference: LLVM 19 llvm-c/{Core,IRReader,TargetMachine,ExecutionEngine}.h and
// llvm-c/Transforms/PassBuilder.h. No LLVM implementation is vendored here.
namespace bolt::native_backend {
std::string macos_deployment_target() {
#if defined(__APPLE__) && defined(BOLT_MACOS_DEPLOYMENT_TARGET)
    return BOLT_MACOS_DEPLOYMENT_TARGET;
#elif defined(__APPLE__) && defined(__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__)
    constexpr auto value = __ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__;
    return std::to_string(value / 10000) + "." + std::to_string((value / 100) % 100) + "." + std::to_string(value % 100);
#else
    return "";
#endif
}
std::string host_target() {
#if defined(_M_X64) || defined(__x86_64__)
    const std::string cpu="x86_64";
#elif defined(_M_ARM64) || defined(__aarch64__)
    const std::string cpu="aarch64";
#elif defined(__linux__) && defined(__riscv) && __riscv_xlen==64
    const std::string cpu="riscv64";
#else
    throw std::runtime_error("the direct Bolt backend currently requires an x86-64, ARM64 or Linux RV64 host");
#endif
#ifdef _WIN32
    return cpu+"-pc-windows-msvc";
#elif defined(__APPLE__)
    return (cpu=="aarch64"?"arm64":"x86_64")+std::string("-apple-macosx")+macos_deployment_target();
#elif defined(__FreeBSD__)
    return cpu+"-unknown-freebsd";
#elif defined(BOLT_LINUX_MUSL)
    return cpu+"-unknown-linux-musl";
#else
    return cpu+"-unknown-linux-gnu";
#endif
}
std::string aot_target(const std::string& requested) {
    if (const auto* target=portable_target(requested)) {
        // Preserve a user-selected iOS version. Always give LLVM the canonical
        // Android triple so x86 uses the NDK's 16-byte call stack alignment.
        if (target->platform=="Android")return std::string(target->triple);
        return requested==target->alias?std::string(target->triple):requested;
    }
    const auto host=host_target();
    if(requested.empty() || requested=="host" || requested==host)return host;
#if defined(__APPLE__)
    for(const std::string arch:{"x86_64","arm64"}) {
        const auto triple=arch+"-apple-macosx"+macos_deployment_target();
        if(requested==arch || requested==triple || requested==arch+"-apple-darwin" ||
           (arch=="arm64" && requested=="aarch64-apple-darwin"))return triple;
    }
#elif defined(BOLT_LINUX_MUSL)
    if(requested==host.substr(0,host.find('-'))+"-linux-musl")return host;
#elif defined(__linux__) && defined(__GLIBC__)
    for(const auto* arch:{"x86_64","aarch64","riscv64"}) {
        const auto triple=std::string(arch)+"-unknown-linux-gnu";
        if(requested==triple || requested==std::string(arch)+"-linux-gnu")return triple;
    }
#endif
    throw std::runtime_error("unsupported native target '"+requested+"' for this compiler (host "+host+")");
}
namespace {
using P=void*;
#if defined(__linux__) && defined(__riscv) && __riscv_xlen == 64
#define BOLT_RISCV_ORC 1
// The LLVM 19 C ABI types LLVMJITEvaluatedSymbol and LLVMOrcCSymbolMapPair.
struct OrcSymbol { std::uint64_t address; std::uint8_t generic_flags, target_flags; };
struct OrcDefinition { P name; OrcSymbol value; };
static_assert(sizeof(OrcSymbol)==16 && sizeof(OrcDefinition)==24);
#endif
struct MCOptions { unsigned OptLevel; int CodeModel; int NoFramePointerElim; int EnableFastISel; P MCJMM; };
class LLVM {
    P library=nullptr;
    template<class F> F load(const char* name) {
#ifdef _WIN32
        auto value=GetProcAddress(static_cast<HMODULE>(library),name);
#else
        auto value=dlsym(library,name);
#endif
        if(!value)throw std::runtime_error(std::string("LLVM C API symbol is unavailable: ")+name+". Use a shared LLVM 19+ build with native code generation and MCJIT enabled.");
        return reinterpret_cast<F>(value);
    }
public:
#define API(ret,n,args) ret (*n) args = nullptr
    API(void,LLVMGetVersion,(unsigned*,unsigned*,unsigned*));
    API(P,LLVMContextCreate,()); API(void,LLVMContextDispose,(P));
    API(P,LLVMCreateMemoryBufferWithMemoryRangeCopy,(const char*,std::size_t,const char*));
    API(int,LLVMParseIRInContext,(P,P,P*,char**));
    API(int,LLVMVerifyModule,(P,int,char**));
    API(void,LLVMDisposeMessage,(char*)); API(void,LLVMDisposeModule,(P));
    API(int,LLVMGetTargetFromTriple,(const char*,P*,char**));
    API(P,LLVMCreateTargetMachineOptions,());
    API(void,LLVMDisposeTargetMachineOptions,(P));
    API(void,LLVMTargetMachineOptionsSetCPU,(P,const char*));
    API(void,LLVMTargetMachineOptionsSetFeatures,(P,const char*));
    API(void,LLVMTargetMachineOptionsSetABI,(P,const char*));
    API(void,LLVMTargetMachineOptionsSetCodeGenOptLevel,(P,int));
    API(void,LLVMTargetMachineOptionsSetRelocMode,(P,int));
    API(P,LLVMCreateTargetMachineWithOptions,(P,const char*,P));
    API(P,LLVMCreateTargetMachine,(P,const char*,const char*,const char*,int,int,int));
    API(void,LLVMDisposeTargetMachine,(P)); API(void,LLVMSetTarget,(P,const char*));
    API(char*,LLVMGetHostCPUName,()); API(char*,LLVMGetHostCPUFeatures,());
    API(P,LLVMCreateTargetDataLayout,(P)); API(char*,LLVMCopyStringRepOfTargetData,(P));
    API(void,LLVMSetDataLayout,(P,const char*)); API(void,LLVMDisposeTargetData,(P));
    API(P,LLVMCreatePassBuilderOptions,()); API(void,LLVMDisposePassBuilderOptions,(P));
    API(P,LLVMRunPasses,(P,const char*,P,P));
    API(char*,LLVMGetErrorMessage,(P)); API(void,LLVMDisposeErrorMessage,(char*));
    API(int,LLVMTargetMachineEmitToMemoryBuffer,(P,P,int,char**,P*));
    API(const char*,LLVMGetBufferStart,(P)); API(std::size_t,LLVMGetBufferSize,(P)); API(void,LLVMDisposeMemoryBuffer,(P));
    API(void,LLVMLinkInMCJIT,()); API(void,LLVMInitializeMCJITCompilerOptions,(MCOptions*,std::size_t));
#ifdef BOLT_WINDOWS_X64_MCJIT
    API(char*,LLVMCreateMessage,(const char*));
    API(P,LLVMCreateSimpleMCJITMemoryManager,(P,decltype(&WindowsX64JitMemory::code),decltype(&WindowsX64JitMemory::data),decltype(&WindowsX64JitMemory::finish),decltype(&WindowsX64JitMemory::destroy)));
#endif
    API(int,LLVMCreateMCJITCompilerForModule,(P*,P,MCOptions*,std::size_t,char**));
    API(void,LLVMDisposeExecutionEngine,(P)); API(std::uint64_t,LLVMGetFunctionAddress,(P,const char*));
    API(P,LLVMGetNamedFunction,(P,const char*));
    API(void,LLVMAddGlobalMapping,(P,P,P));
#ifdef BOLT_RISCV_ORC
    API(P,LLVMOrcCreateLLJIT,(P*,P));
    API(P,LLVMOrcDisposeLLJIT,(P));
    API(void,LLVMConsumeError,(P));
    API(P,LLVMOrcLLJITGetMainJITDylib,(P));
    API(P,LLVMOrcLLJITMangleAndIntern,(P,const char*));
    API(P,LLVMOrcAbsoluteSymbols,(OrcDefinition*,std::size_t));
    API(P,LLVMOrcJITDylibDefine,(P,P));
    API(void,LLVMOrcDisposeMaterializationUnit,(P));
    API(P,LLVMOrcLLJITAddObjectFile,(P,P,P));
    API(P,LLVMOrcLLJITLookup,(P,std::uint64_t*,const char*));
#endif
#undef API
    std::string version;
    explicit LLVM(const std::string& supplied) {
        std::vector<std::string> paths;
        if(!supplied.empty())paths.push_back(supplied);
        else {
            if(const auto* e=std::getenv("BOLT_LLVM_LIBRARY"))paths.emplace_back(e);
#ifdef _WIN32
            // Embedders often load BoltCompiler.dll by its full path while their executable
            // and current directory are elsewhere. Resolve the bundled LLVM next to this
            // module without altering the host's process-wide DLL search directories.
            static wchar_t module_anchor=0;
            HMODULE owner=nullptr;
            if(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                  &module_anchor,&owner)) {
                std::wstring name(32768,L'\0');
                auto length=GetModuleFileNameW(owner,name.data(),static_cast<DWORD>(name.size()));
                if(length && length<name.size()){
                    name.resize(length);
                    paths.push_back(bolt::path_to_utf8(std::filesystem::path(name).parent_path()/L"LLVM-C.dll"));
                }
            }
            paths.insert(paths.end(),{"LLVM-C.dll","libLLVM.dll","LLVM.dll"});
#elif defined(__APPLE__)
            paths.insert(paths.end(),{"@loader_path/llvm/lib/libLLVM.19.1.dylib","libLLVM.dylib","/opt/homebrew/opt/llvm/lib/libLLVM.dylib","/usr/local/opt/llvm/lib/libLLVM.dylib"});
#elif defined(__FreeBSD__)
            Dl_info owner{};
            if(dladdr(reinterpret_cast<const void*>(&host_target),&owner)&&owner.dli_fname) {
                const auto bundled=std::filesystem::absolute(owner.dli_fname).parent_path()/"llvm/lib/libLLVM.so.19.1";
                paths.push_back(bundled.string());
            }
            paths.insert(paths.end(),{"libLLVM.so.19.1","libLLVM.so","/usr/local/llvm19/lib/libLLVM.so",
                                      "/usr/local/llvm20/lib/libLLVM.so","/usr/local/llvm21/lib/libLLVM.so"});
#else
            paths.insert(paths.end(),{"libLLVM.so.19.1","libLLVM-19.so","libLLVM.so.20.1","libLLVM-20.so","libLLVM.so.21.1","libLLVM-21.so","libLLVM.so.22.1","libLLVM-22.so","libLLVM.so"});
#endif
        }
        for(const auto& p:paths){
#ifdef _WIN32
            auto wide=bolt::path_from_utf8(p).wstring();library=LoadLibraryW(wide.c_str());
#else
            library=dlopen(p.c_str(),RTLD_NOW|RTLD_LOCAL);
#endif
            if(library)break;
        }
        if(!library)throw std::runtime_error("LLVM shared library not found. Install/bundle LLVM 19+ or set BOLT_LLVM_LIBRARY to its shared library. No C++ compiler is invoked by the LLVM backend.");
#define GET(n) n=load<decltype(n)>(#n)
        GET(LLVMGetVersion); GET(LLVMContextCreate);GET(LLVMContextDispose);GET(LLVMCreateMemoryBufferWithMemoryRangeCopy);
        GET(LLVMParseIRInContext);GET(LLVMVerifyModule);GET(LLVMDisposeMessage);GET(LLVMDisposeModule);GET(LLVMGetTargetFromTriple);
        GET(LLVMCreateTargetMachineOptions);GET(LLVMDisposeTargetMachineOptions);GET(LLVMTargetMachineOptionsSetCPU);
        GET(LLVMTargetMachineOptionsSetFeatures);GET(LLVMTargetMachineOptionsSetABI);GET(LLVMTargetMachineOptionsSetCodeGenOptLevel);
        GET(LLVMTargetMachineOptionsSetRelocMode);GET(LLVMCreateTargetMachineWithOptions);
        GET(LLVMCreateTargetMachine);GET(LLVMDisposeTargetMachine);GET(LLVMSetTarget);GET(LLVMGetHostCPUName);GET(LLVMGetHostCPUFeatures);GET(LLVMCreateTargetDataLayout);GET(LLVMCopyStringRepOfTargetData);
        GET(LLVMSetDataLayout);GET(LLVMDisposeTargetData);GET(LLVMCreatePassBuilderOptions);GET(LLVMDisposePassBuilderOptions);GET(LLVMRunPasses);
        GET(LLVMGetErrorMessage);GET(LLVMDisposeErrorMessage);GET(LLVMTargetMachineEmitToMemoryBuffer);GET(LLVMGetBufferStart);GET(LLVMGetBufferSize);GET(LLVMDisposeMemoryBuffer);
#ifdef BOLT_WINDOWS_X64_MCJIT
        GET(LLVMCreateMessage);GET(LLVMCreateSimpleMCJITMemoryManager);
#endif
        GET(LLVMLinkInMCJIT);GET(LLVMInitializeMCJITCompilerOptions);GET(LLVMCreateMCJITCompilerForModule);GET(LLVMDisposeExecutionEngine);GET(LLVMGetFunctionAddress);GET(LLVMGetNamedFunction);GET(LLVMAddGlobalMapping);
#ifdef BOLT_RISCV_ORC
        GET(LLVMOrcCreateLLJIT);GET(LLVMOrcDisposeLLJIT);GET(LLVMConsumeError);
        GET(LLVMOrcLLJITGetMainJITDylib);GET(LLVMOrcLLJITMangleAndIntern);
        GET(LLVMOrcAbsoluteSymbols);GET(LLVMOrcJITDylibDefine);GET(LLVMOrcDisposeMaterializationUnit);
        GET(LLVMOrcLLJITAddObjectFile);GET(LLVMOrcLLJITLookup);
#endif
#undef GET
        unsigned major=0,minor=0,patch=0;LLVMGetVersion(&major,&minor,&patch);
        if(major<19)throw std::runtime_error("Bolt direct code generation requires LLVM 19 or newer");
        version=std::to_string(major)+"."+std::to_string(minor)+"."+std::to_string(patch);
        // Initialize the supported targets when present. The selected target must
        // be supported by the actual LLVM library; no unsupported host fallback.
        for(const char* arch:{"X86","AArch64","RISCV","ARM","WebAssembly"})for(const char* part:{"TargetInfo","Target","TargetMC","AsmPrinter","AsmParser"}) {
            auto n="LLVMInitialize"+std::string(arch)+part;
#ifdef _WIN32
            auto p=GetProcAddress(static_cast<HMODULE>(library),n.c_str());
#else
            auto p=dlsym(library,n.c_str());
#endif
            if(p)reinterpret_cast<void(*)()>(p)();
        }
        LLVMLinkInMCJIT();
    }
    std::string message(char* p) {std::string result=p?p:"unspecified LLVM error";if(p)LLVMDisposeMessage(p);return result;}
};
std::mutex llvm_mutex;
// LLVM CPU name and feature string for Options::cpu; empty selects baseline "generic".
std::pair<std::string,std::string> machine_cpu(LLVM& api,const Options& opt){
    if(opt.cpu.empty())return {"generic",""};
    if(opt.cpu!="native")return {opt.cpu,""};
    return {api.message(api.LLVMGetHostCPUName()),api.message(api.LLVMGetHostCPUFeatures())};
}
std::string cpu_identity(LLVM& api,const Options& opt){
    if(opt.cpu!="native")return opt.cpu;
    const auto [cpu,features]=machine_cpu(api,opt);
    return "native:"+cpu+":"+features;
}
LLVM& library(const Options& opt) {
    // Keep the shared library loaded for the process (LLVM owns global target
    // registries), but own and release each C-API bridge at normal shutdown.
    static std::unordered_map<std::string,std::unique_ptr<LLVM>> instances;
    std::string key=opt.llvm_library;
    if(key.empty())if(const auto* env=std::getenv("BOLT_LLVM_LIBRARY"))key=env;
    auto it=instances.find(key);if(it!=instances.end())return *it->second;
    auto value=std::make_unique<LLVM>(key);auto* ptr=value.get();instances.emplace(key,std::move(value));return *ptr;
}
struct Build {
    LLVM& api;P context=nullptr,module=nullptr,machine=nullptr;
    explicit Build(LLVM& a,std::string_view text,const Options& opt):api(a){
        const auto triple=aot_target(opt.target);
        context=api.LLVMContextCreate();
        try {
            auto buf=api.LLVMCreateMemoryBufferWithMemoryRangeCopy(text.data(),text.size(),"bolt-native-ir");
            char* error=nullptr;
            if(api.LLVMParseIRInContext(context,buf,&module,&error))throw std::runtime_error("invalid generated LLVM IR: "+api.message(error));
            if(api.LLVMVerifyModule(module,2,&error))throw std::runtime_error("LLVM verification failed: "+api.message(error));
            if(error)api.LLVMDisposeMessage(error);
            P target=nullptr;error=nullptr;
            if(api.LLVMGetTargetFromTriple(triple.c_str(),&target,&error))throw std::runtime_error(api.message(error));
            if(triple.starts_with("riscv64-")) {
                auto settings=api.LLVMCreateTargetMachineOptions();
                api.LLVMTargetMachineOptionsSetCPU(settings,"generic-rv64");
                api.LLVMTargetMachineOptionsSetFeatures(settings,"+m,+a,+f,+d,+c,+zicsr,+zifencei");
                api.LLVMTargetMachineOptionsSetABI(settings,"lp64d");
                api.LLVMTargetMachineOptionsSetCodeGenOptLevel(settings,opt.release?3:0);
                api.LLVMTargetMachineOptionsSetRelocMode(settings,2);
                machine=api.LLVMCreateTargetMachineWithOptions(target,triple.c_str(),settings);
                api.LLVMDisposeTargetMachineOptions(settings);
            } else {
                const bool wasm_threads=triple.starts_with("wasm64-") && api.LLVMGetNamedFunction(module,"pthread_create");
                const auto [cpu,features]=machine_cpu(api,opt);
                machine=api.LLVMCreateTargetMachine(target,triple.c_str(),cpu.c_str(),
                    wasm_threads?"+atomics,+bulk-memory":features.c_str(),opt.release?3:0,2,0);
            }
            if(!machine)throw std::runtime_error("LLVM could not create a target machine for "+triple);
            api.LLVMSetTarget(module,triple.c_str());auto layout=api.LLVMCreateTargetDataLayout(machine);auto dl=api.LLVMCopyStringRepOfTargetData(layout);
            api.LLVMSetDataLayout(module,dl);api.LLVMDisposeMessage(dl);api.LLVMDisposeTargetData(layout);
            if(opt.release){auto passes=api.LLVMCreatePassBuilderOptions();auto e=api.LLVMRunPasses(module,"default<O3>",machine,passes);api.LLVMDisposePassBuilderOptions(passes);if(e){auto msg=api.LLVMGetErrorMessage(e);std::string s=msg;api.LLVMDisposeErrorMessage(msg);throw std::runtime_error("LLVM optimization failed: "+s);}}
        }catch(...){clear();throw;}
    }
    void clear(){if(module)api.LLVMDisposeModule(module);if(machine)api.LLVMDisposeTargetMachine(machine);if(context)api.LLVMContextDispose(context);module=machine=context=nullptr;}
    ~Build(){clear();}
};
#ifdef BOLT_RISCV_ORC
// RV64 ELF needs JITLink relocations. Feed ORC the same LP64D object used
// by the AOT path so calls into C or C++ use the hard-float ABI in both modes.
class OrcImage final : public JitImage {
    LLVM& api;
    P engine;
    std::unordered_map<std::string,P> exports;
public:
    OrcImage(LLVM& api,P engine,std::unordered_map<std::string,P> exports)
        : api(api),engine(engine),exports(std::move(exports)) {}
    ~OrcImage() override {
        std::lock_guard lock(llvm_mutex);
        if(auto error=api.LLVMOrcDisposeLLJIT(engine))api.LLVMConsumeError(error);
    }
    P symbol(const std::string& name)const override {
        auto found=exports.find(name);
        if(found==exports.end())throw std::runtime_error("JIT export not found: "+name);
        return found->second;
    }
};
void check_orc(LLVM& api,P error){
    if(!error)return;
    auto message=api.LLVMGetErrorMessage(error);
    std::string text=message;
    api.LLVMDisposeErrorMessage(message);
    throw std::runtime_error("LLVM ORC JIT: "+text);
}
std::unique_ptr<JitImage> riscv_jit(Build& build,const ir::Module& module,const std::vector<Symbol>& symbols){
    auto& api=build.api;
    P engine=nullptr;
    check_orc(api,api.LLVMOrcCreateLLJIT(&engine,nullptr));
    try{
        auto dylib=api.LLVMOrcLLJITGetMainJITDylib(engine);
        std::vector<OrcDefinition> definitions;
        definitions.reserve(symbols.size());
        for(const auto& symbol:symbols)if(api.LLVMGetNamedFunction(build.module,symbol.name)){
            constexpr std::uint8_t exported_callable=1u|4u;
            auto name=api.LLVMOrcLLJITMangleAndIntern(engine,symbol.name);
            definitions.push_back({name,{reinterpret_cast<std::uintptr_t>(symbol.address),exported_callable,0}});
        }
        if(!definitions.empty()){
            auto unit=api.LLVMOrcAbsoluteSymbols(definitions.data(),definitions.size());
            if(auto error=api.LLVMOrcJITDylibDefine(dylib,unit)){
                api.LLVMOrcDisposeMaterializationUnit(unit);
                check_orc(api,error);
            }
        }
        P object=nullptr;
        char* diagnostic=nullptr;
        if(api.LLVMTargetMachineEmitToMemoryBuffer(build.machine,build.module,1,&diagnostic,&object))
            throw std::runtime_error("LLVM object generation failed: "+api.message(diagnostic));
        check_orc(api,api.LLVMOrcLLJITAddObjectFile(engine,dylib,object));
        std::unordered_map<std::string,P> exports;
        for(const auto& function:module.functions)if(function.exported){
            std::uint64_t address=0;
            check_orc(api,api.LLVMOrcLLJITLookup(engine,&address,function.name.c_str()));
            exports.emplace(function.name,reinterpret_cast<P>(static_cast<std::uintptr_t>(address)));
        }
        return std::make_unique<OrcImage>(api,engine,std::move(exports));
    }catch(...){
        if(auto error=api.LLVMOrcDisposeLLJIT(engine))api.LLVMConsumeError(error);
        throw;
    }
}
#endif
class LLVMImage final:public JitImage {
    LLVM& api;P engine,context;std::unordered_map<std::string,P> exports;
public:
    LLVMImage(LLVM& a,P e,P c,std::unordered_map<std::string,P> names):api(a),engine(e),context(c),exports(std::move(names)){}
    ~LLVMImage() override {std::lock_guard lock(llvm_mutex);api.LLVMDisposeExecutionEngine(engine);api.LLVMContextDispose(context);}
    P symbol(const std::string& s)const override {auto i=exports.find(s);if(i==exports.end())throw std::runtime_error("JIT export not found: "+s);return i->second;}
};
}
std::string llvm_version(const Options& opt){std::lock_guard lock(llvm_mutex);return library(opt).version;}
std::string target_cpu(const std::string& requested,const std::string& triple){
    if(requested.empty()||requested=="baseline"||requested=="x86-64")return {};
    if(requested!="native"&&requested!="x86-64-v2"&&requested!="x86-64-v3"&&requested!="x86-64-v4")
        throw std::runtime_error("--cpu requires baseline, native, x86-64-v2, x86-64-v3 or x86-64-v4");
    if(!triple.starts_with("x86_64-"))throw std::runtime_error("--cpu "+requested+" requires an x86-64 target; "+triple+" is not one");
    if(requested=="native"&&triple!=host_target())throw std::runtime_error("--cpu native requires the host target");
    return requested;
}
std::string cpu_identity(const Options& opt){
    if(opt.cpu!="native")return opt.cpu;
    std::lock_guard lock(llvm_mutex);return cpu_identity(library(opt),opt);
}
std::vector<std::uint8_t> llvm_object(const ir::Module& m,const Options& opt){
    return llvm_object_from_text(ir::llvm_text(m,aot_target(opt.target),opt.debug_symbols,opt.release),opt);
}
namespace {
// Opt-in (--split-runtime): a freestanding Windows x64 release module carries
// most of the Bolt runtime it reaches. Large runtime functions are usually
// identical between builds, so they can be compiled into a separate object and
// reused from a cache keyed by that module's text. Only the program part is
// optimized each time. Calls into the split runtime are not inlined, which can
// slow down programs whose hot loops depend on such functions.
struct SplitFunction { std::string name, text; std::size_t lines = 0; bool internal = false, inline_only = false; };
std::uint64_t fnv1a(std::string_view text, std::uint64_t hash = 14695981039346656037ull) {
    for (unsigned char c : text) { hash ^= c; hash *= 1099511628211ull; }
    return hash;
}
std::string hex64(std::uint64_t value) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string out(16, '0');
    for (int i = 15; i >= 0; --i, value >>= 4) out[i] = digits[value & 15];
    return out;
}
bool symbol_char(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.' || c == '$'; }
template<class F> void each_symbol(std::string_view text, F&& f) {
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '@') continue;
        std::size_t j = i + 1;
        while (j < text.size() && symbol_char(text[j])) ++j;
        if (j > i + 1) f(text.substr(i + 1, j - i - 1), i, j);
        i = j - 1;
    }
}
std::string rename_symbols(std::string_view text, const std::unordered_map<std::string, std::string>& names) {
    std::string out;
    std::size_t copied = 0;
    each_symbol(text, [&](std::string_view symbol, std::size_t begin, std::size_t end) {
        const auto found = names.find(std::string(symbol));
        if (found == names.end()) return;
        out.append(text.substr(copied, begin + 1 - copied));
        out += found->second;
        copied = end;
    });
    out.append(text.substr(copied));
    return out;
}
std::string externalize(std::string line) {
    for (const char* linkage : {"define internal ", "define private "})
        if (line.starts_with(linkage)) return "define " + line.substr(std::strlen(linkage));
    for (const char* linkage : {" = internal ", " = private "})
        if (auto at = line.find(linkage); at != std::string::npos) return line.substr(0, at) + " = " + line.substr(at + std::strlen(linkage));
    return line;
}
// "define internal fastcc i32 @f(ptr %r1, i64 %r2) attrs {" -> "declare fastcc i32 @f(ptr, i64)"
std::string declaration(const std::string& head) {
    const auto at = head.find('@');
    std::string prefix = head.substr(7, at - 7);
    for (const char* word : {"internal ", "private ", "dso_local "})
        if (auto p = prefix.find(word); p != std::string::npos) prefix.erase(p, std::strlen(word));
    const auto open = head.find('(', at);
    int depth = 0;
    std::size_t close = open;
    for (; close < head.size(); ++close) {
        if (head[close] == '(' || head[close] == '{' || head[close] == '[' || head[close] == '<') ++depth;
        if (head[close] == ')' || head[close] == '}' || head[close] == ']' || head[close] == '>') if (--depth == 0) break;
    }
    std::string params, current;
    depth = 0;
    auto flush = [&] {
        auto value = current;
        while (!value.empty() && value.front() == ' ') value.erase(value.begin());
        if (auto space = value.rfind(' '); space != std::string::npos && value[space + 1] == '%') value.resize(space);
        if (!value.empty()) params += (params.empty() ? "" : ", ") + value;
        current.clear();
    };
    for (std::size_t i = open + 1; i < close; ++i) {
        const char c = head[i];
        if (c == '{' || c == '[' || c == '<' || c == '(') ++depth;
        if (c == '}' || c == ']' || c == '>' || c == ')') --depth;
        if (c == ',' && depth == 0) flush(); else current += c;
    }
    flush();
    return "declare " + prefix + head.substr(at, open - at) + "(" + params + ")";
}
// "@g = internal constant <{ ptr }> <{ ptr @f }>, align 8" -> "@g = external constant <{ ptr }>"
std::string global_declaration(const std::string& name, const std::string& line) {
    auto kind = line.find(" constant ");
    std::string word = "constant";
    if (const auto g = line.find(" global "); g != std::string::npos && (kind == std::string::npos || g < kind)) { kind = g; word = "global"; }
    std::size_t i = kind + word.size() + 2, depth = 0, end = i;
    for (; end < line.size(); ++end) {
        const char c = line[end];
        if (c == '[' || c == '{' || c == '<') ++depth;
        if (c == ']' || c == '}' || c == '>') --depth;
        if (c == ' ' && depth == 0) break;
    }
    return "@" + name + " = external " + word + " " + line.substr(i, end - i);
}
bool string_constant(const std::string& line) { return line.find(" constant [") != std::string::npos && line.find(" x i8] c\"") != std::string::npos; }

struct RuntimeSplit { std::string program, runtime; };
std::optional<RuntimeSplit> split_runtime(std::string_view text, std::size_t min_lines) {
    std::vector<std::string> other;
    std::vector<SplitFunction> functions;
    std::unordered_map<std::string, std::string> globals;
    std::vector<std::string> global_order;
    for (std::size_t pos = 0; pos < text.size();) {
        auto end = text.find('\n', pos);
        if (end == std::string_view::npos) end = text.size();
        std::string line(text.substr(pos, end - pos));
        pos = end + 1;
        if (line.starts_with("define ")) {
            SplitFunction f;
            const auto at = line.find('@');
            f.name = line.substr(at + 1, line.find('(', at) - at - 1);
            f.internal = line.starts_with("define internal ") || line.starts_with("define private ");
            f.inline_only = line.find("alwaysinline") != std::string::npos;
            f.text = line + "\n";
            while (pos < text.size()) {
                auto stop = text.find('\n', pos);
                if (stop == std::string_view::npos) stop = text.size();
                const auto body = text.substr(pos, stop - pos);
                f.text.append(body).push_back('\n');
                ++f.lines;
                pos = stop + 1;
                if (body == "}") break;
            }
            functions.push_back(std::move(f));
        } else if (line.starts_with("@") && line.find(" = ") != std::string::npos) {
            const auto name = line.substr(1, line.find(" = ") - 1);
            global_order.push_back(name);
            globals.emplace(name, std::move(line));
        } else other.push_back(std::move(line));
    }
    std::unordered_map<std::string, std::size_t> index;
    for (std::size_t i = 0; i < functions.size(); ++i) index.emplace(functions[i].name, i);
    std::vector<bool> runtime(functions.size(), false);
    for (std::size_t i = 0; i < functions.size(); ++i) {
        const auto& f = functions[i];
        if (!f.internal || f.inline_only || f.lines < min_lines) continue;
        if (!f.name.starts_with("b_Bolt_2eRuntime_2e") && !f.name.starts_with("b_System_2e")) continue;
        bool movable = true;
        each_symbol(f.text, [&](std::string_view symbol, std::size_t, std::size_t) {
            const auto g = globals.find(std::string(symbol));
            if (g != globals.end() && (g->second.find("thread_local") != std::string::npos ||
                                       g->second.find(" section ") != std::string::npos ||
                                       g->second.find("appending") != std::string::npos)) movable = false;
        });
        runtime[i] = movable;
    }
    if (std::none_of(runtime.begin(), runtime.end(), [](bool b) { return b; })) return std::nullopt;
    // Names that cross the module boundary in either direction.
    std::unordered_set<std::string> from_runtime, from_program;
    for (std::size_t i = 0; i < functions.size(); ++i)
        each_symbol(functions[i].text, [&](std::string_view symbol, std::size_t, std::size_t) {
            (runtime[i] ? from_runtime : from_program).emplace(symbol);
        });
    for (const auto& name : global_order)  // a constant in the program can refer to runtime code
        each_symbol(globals[name], [&](std::string_view symbol, std::size_t, std::size_t) { from_program.emplace(symbol); });
    RuntimeSplit out;
    std::string& p = out.program;
    std::string& r = out.runtime;
    std::unordered_map<std::string, std::string> renamed;
    std::vector<std::string> runtime_globals;
    // The IR parser reads target definitions only at the start of a module.
    for (const auto& line : other)
        if (line.starts_with("target ")) { p += line + "\n"; r += line + "\n"; }
    for (const auto& name : global_order) {
        const auto& line = globals[name];
        const bool shared = from_runtime.contains(name);
        if (shared && string_constant(line)) {
            const auto value = line.substr(line.find(" = ") + 3);
            const auto copy = "bolt.rt.str." + hex64(fnv1a(value));
            if (renamed.emplace(name, copy).second) runtime_globals.push_back("@" + copy + " = linkonce_odr hidden unnamed_addr " + value.substr(value.find("constant")));
            p += line + "\n";
        } else if (shared) {
            p += externalize(line) + "\n";
            runtime_globals.push_back(global_declaration(name, line));
        } else p += line + "\n";
    }
    for (const auto& line : other) {
        if (line.starts_with("target ")) continue;
        if (line.starts_with("module asm")) { p += line + "\n"; continue; }
        p += line + "\n";
        r += line + "\n";
    }
    std::sort(runtime_globals.begin(), runtime_globals.end());
    runtime_globals.erase(std::unique(runtime_globals.begin(), runtime_globals.end()), runtime_globals.end());
    for (const auto& line : runtime_globals) r += line + "\n";
    std::vector<std::string> runtime_text;
    for (std::size_t i = 0; i < functions.size(); ++i) {
        const auto& f = functions[i];
        const auto head = f.text.substr(0, f.text.find('\n'));
        if (runtime[i]) {
            runtime_text.push_back(rename_symbols(externalize(head) + f.text.substr(head.size()), renamed));
            if (from_program.contains(f.name)) p += declaration(head) + "\n";
        } else {
            if (from_runtime.contains(f.name)) {
                p += externalize(head) + f.text.substr(head.size());
                r += declaration(head) + "\n";
            } else p += f.text;
        }
    }
    // Keep a stable order so that the cache key only depends on the functions used.
    std::sort(runtime_text.begin(), runtime_text.end());
    for (const auto& f : runtime_text) r += f;
    return out;
}
std::vector<std::uint8_t> emit_object(LLVM& api, std::string_view text, const Options& opt) {
    Build b(api, text, opt);
    char* error = nullptr;
    P buffer = nullptr;
    if (api.LLVMTargetMachineEmitToMemoryBuffer(b.machine, b.module, 1, &error, &buffer))
        throw std::runtime_error("LLVM object generation failed: " + api.message(error));
    const auto* start = reinterpret_cast<const std::uint8_t*>(api.LLVMGetBufferStart(buffer));
    std::vector<std::uint8_t> bytes(start, start + api.LLVMGetBufferSize(buffer));
    api.LLVMDisposeMemoryBuffer(buffer);
    return bytes;
}
#ifdef _WIN32
std::optional<std::vector<std::uint8_t>> split_object(LLVM& api, std::string_view text, const Options& opt) {
    if (!opt.split_runtime || !opt.extra_objects || !opt.release || opt.debug_symbols) return std::nullopt;
    if (text.find("\"probe-stack\"=\"bolt_stack_probe\"") == std::string_view::npos) return std::nullopt;
    // Smaller functions stay with the program, where LLVM can still inline them.
    constexpr std::size_t min_lines = 40;
    auto split = split_runtime(text, min_lines);
    if (!split) return std::nullopt;
    const auto key = hex64(fnv1a(split->runtime, fnv1a("bolt-runtime-split-v1\n" + api.version + "\n" + aot_target(opt.target) + (opt.cpu.empty() ? std::string{} : "\n" + cpu_identity(api, opt)))));
    const auto directory = std::filesystem::temp_directory_path() / "bolt-runtime-objects";
    const auto object = directory / (key + ".obj");
    std::error_code ignored;
    if (!std::filesystem::is_regular_file(object, ignored)) {
        const auto bytes = emit_object(api, split->runtime, opt);
        std::filesystem::create_directories(directory, ignored);
        const auto staging = directory / (key + ".tmp" + std::to_string(GetCurrentProcessId()));
        {
            std::ofstream file(staging, std::ios::binary);
            file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            if (!file) throw std::runtime_error("cannot write the runtime object cache");
        }
        std::filesystem::rename(staging, object, ignored);
        if (ignored) std::filesystem::remove(staging, ignored);
    }
    opt.extra_objects->push_back(bolt::path_to_utf8(object));
    return emit_object(api, split->program, opt);
}
#endif
}
std::vector<std::uint8_t> llvm_object_from_text(std::string_view text,const Options& opt){
    std::lock_guard lock(llvm_mutex);auto& api=library(opt);
#ifdef _WIN32
    if(auto split=split_object(api,text,opt))return std::move(*split);
#endif
    Build b(api,text,opt);char* error=nullptr;P buffer=nullptr;
    if(api.LLVMTargetMachineEmitToMemoryBuffer(b.machine,b.module,1,&error,&buffer))throw std::runtime_error("LLVM object generation failed: "+api.message(error));
    const auto* start=reinterpret_cast<const std::uint8_t*>(api.LLVMGetBufferStart(buffer));auto size=api.LLVMGetBufferSize(buffer);std::vector<std::uint8_t> bytes(start,start+size);api.LLVMDisposeMemoryBuffer(buffer);return bytes;
}
#if defined(_WIN32) && (defined(__aarch64__) || defined(_M_ARM64))
std::unique_ptr<JitImage> windows_arm64_llvm_image(const ir::Module&,const std::vector<Symbol>&,const Options&);
#endif
std::unique_ptr<JitImage> llvm_jit(const ir::Module& m,const std::vector<Symbol>& symbols,const Options& opt){
    if(aot_target(opt.target)!=host_target())throw std::runtime_error("JIT compilation requires the host target");
#if defined(_WIN32) && (defined(__aarch64__) || defined(_M_ARM64))
    return windows_arm64_llvm_image(m,symbols,opt);
#else
    std::lock_guard lock(llvm_mutex);auto& api=library(opt);
    Build b(api,ir::llvm_text(m,aot_target(opt.target),opt.debug_symbols,opt.release),opt);
#ifdef BOLT_RISCV_ORC
    return riscv_jit(b,m,symbols);
#else
    const auto module=b.module;
    MCOptions options{};api.LLVMInitializeMCJITCompilerOptions(&options,sizeof(options));options.OptLevel=opt.release?3u:0u;options.NoFramePointerElim=opt.debug_symbols?1:0;options.EnableFastISel=opt.release?0:1;
#ifdef BOLT_WINDOWS_X64_MCJIT
    auto memory = std::make_unique<WindowsX64JitMemory>(api.LLVMCreateMessage);
    options.MCJMM = api.LLVMCreateSimpleMCJITMemoryManager(memory.get(), WindowsX64JitMemory::code,
        WindowsX64JitMemory::data, WindowsX64JitMemory::finish, WindowsX64JitMemory::destroy);
    if (!options.MCJMM) throw std::runtime_error("Could not create the Windows x64 JIT memory manager");
    memory.release(); // MCJIT owns the manager and its callbacks from this point.
#endif
    P engine=nullptr;char* error=nullptr;
    if(api.LLVMCreateMCJITCompilerForModule(&engine,b.module,&options,sizeof(options),&error))throw std::runtime_error("LLVM JIT initialization failed: "+api.message(error));
    b.module=nullptr;
    try{
        // Resolve host callbacks per image; two engines can register the same
        // external name with different targets without sharing LLVM global state.
        for(const auto& s:symbols)
            if(auto declaration=api.LLVMGetNamedFunction(module,s.name))
                api.LLVMAddGlobalMapping(engine,declaration,s.address);
        std::unordered_map<std::string,P> names;for(const auto& f:m.functions)if(f.exported){auto address=api.LLVMGetFunctionAddress(engine,f.name.c_str());if(!address)throw std::runtime_error("LLVM JIT export is missing: "+f.name);names.emplace(f.name,reinterpret_cast<P>(static_cast<std::uintptr_t>(address)));}
        auto result=std::make_unique<LLVMImage>(api,engine,b.context,std::move(names));b.context=nullptr;return result;
    }catch(...){api.LLVMDisposeExecutionEngine(engine);throw;}
#endif
#endif
}
} // namespace bolt::native_backend
