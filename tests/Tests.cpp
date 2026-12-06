#include <bolt/Bolt.hpp>
#include <bolt/Native.hpp>
#include <bolt/Path.hpp>
#include <bolt/library/Exceptions.hpp>
#include "../src/EditorBodyCheck.hpp"
#include "../src/tooling/Json.hpp"
#include "ArenaCppOwnership.hpp"
#include "ArenaValueOwnership.hpp"
#include <functional>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace {
#include "FeatureCases.hpp"
#include "VariadicGenericCases.hpp"
#include "GenericConstantCases.hpp"
#include "ThisCases.hpp"
#include "IterationCases.hpp"
#include "ExtensionMethodCases.hpp"
#include "DefaultCases.hpp"
#include "ArenaCases.hpp"
#include "NumericParsingCases.hpp"
#include "RectArrayCases.hpp"
#include "SizeOfFormattingCases.hpp"
int passed = 0, failed = 0;
std::string wrap(const std::string& body) { return "static class Program { public: void Main() { " + body + " } }"; }
std::string run(const std::string& source, const std::string& input = {}, bolt::ExecutionOptions options = {}) {
    std::istringstream in(input); std::ostringstream out;
    bolt::Runtime runtime(bolt::compile_source(source, "test.bolt"), options, &in, &out);
    if (runtime.run() != 0) throw std::runtime_error("unexpected nonzero exit");
    return out.str();
}
void check(bool condition, const std::string& message) { if (!condition) throw std::runtime_error(message); }
void test(const std::string& name, const std::function<void()>& function) {
    try { function(); ++passed; std::cout << "PASS " << name << '\n'; }
    catch (const std::exception& error) { ++failed; std::cerr << "FAIL " << name << ": " << error.what() << '\n'; }
}
void output(const std::string& name, const std::string& body, const std::string& expected) {
    test(name, [&] { const auto actual = run(wrap(body)); check(actual == expected, "expected [" + expected + "], got [" + actual + "]"); });
}
void rejects(const std::string& name, const std::string& source, const std::string& fragment, bool execute = false,
             bolt::ExecutionOptions options = {}) {
    test(name, [&] {
        try {
            if (execute) (void)run(source, {}, options);
            else (void)bolt::compile_source(source, "invalid.bolt");
        } catch (const std::exception& error) {
            check(std::string(error.what()).find(fragment) != std::string::npos,
                "wrong diagnostic: " + std::string(error.what()));
            return;
        }
        throw std::runtime_error("expected failure containing: " + fragment);
    });
}
} // namespace
int main() {
    test("editor-parse-retains-complete-raw-locals-and-physical-type-syntax", [] {
        const auto path=std::filesystem::weakly_canonical(std::filesystem::absolute("RawPrefixEditorFixture.bolt"));
        const auto file=bolt::path_to_utf8(path);
        std::string source="namespace Model; class C { int Compute() {\r\n";
        for(int i=0;i<96;++i)
            source+="const Box<int> value"+std::to_string(i)+" = Make<int>("+std::to_string(1000+i)+");\r\n";
        source+="return value95; } }";
        bolt::ParseCache cache;
        auto load=[&](const std::string& text) {
            bolt::ParseCacheScope session(cache);
            bolt::ProjectSyntax syntax;
            (void)bolt::load_project(bolt::ProjectInputs{},path,{{file,text}},false,false,{},nullptr,&syntax);
            check(syntax.files.size()==1,"missing physical parse tree");
        };
        auto same_token=[](const bolt::Token& a,const bolt::Token& b) {
            return a.kind==b.kind && a.text==b.text && a.at.file==b.at.file && a.at.offset==b.at.offset &&
                   a.at.line==b.at.line && a.at.column==b.at.column && a.at.length==b.at.length;
        };
        auto compare=[&](const std::string& text) {
            auto clean=bolt::parse(text,file);
            const auto& cached=*cache.syntax(file);
            check(cached.sources.at(file)==text && cached.active_sources.at(file)==text,"masked physical source escaped");
            check(cached.source_types.size()==clean.source_types.size(),"lost parser type annotations");
            for(std::size_t i=0;i<clean.source_types.size();++i) {
                const auto& a=clean.source_types[i];const auto& b=cached.source_types[i];
                check(same_token(a.token,b.token) && a.name==b.name && a.owner==b.owner &&
                      a.namespace_name==b.namespace_name && a.imports==b.imports && a.concept_name==b.concept_name,
                      "type annotation order, scope or span changed");
            }
            const auto& old=clean.classes.front().methods.front().body->statements;
            const auto& now=cached.classes.front().methods.front().body->statements;
            check(old.size()==97 && now.size()==old.size(),"wrong number of complete statements");
            for(std::size_t i=0;i+1<old.size();++i) {
                const auto& a=*old[i];const auto& b=*now[i];
                check(a.kind==b.kind && a.constant==b.constant && same_token(a.token,b.token) &&
                      same_token(a.name_token,b.name_token) && a.type==b.type && a.name==b.name,"raw declaration changed");
                const auto& x=*a.expression;const auto& y=*b.expression;
                check(x.kind==y.kind && x.args.size()==y.args.size() && x.args.size()>=2 &&
                      same_token(x.args.back()->token,y.args.back()->token),"raw initializer changed");
            }
        };
        load(source);
        auto changed=source;
        changed.erase(changed.find("const Box<int> value90 "),6);
        changed.replace(changed.find("1090"),4,"73165");
        load(changed);compare(changed);
        auto invalid=changed;
        invalid.erase(invalid.find("73165)")+5,1);
        auto diagnostic=[&](auto attempt) {
            try {attempt();} catch(const bolt::Error& e){
                return bolt::format_diagnostics_json({e.diagnostic})+e.diagnostic.source_line+std::to_string(e.diagnostic.location.offset);
            }
            throw std::runtime_error("expected a parse error");
        };
        check(diagnostic([&]{load(invalid);})==diagnostic([&]{(void)bolt::parse(invalid,file);}),"unfinished edit lost its diagnostic span");
        compare(changed);
        load(source);compare(source);
    });
    test("editor-rebinds-one-body-and-retains-fresh-cross-file-locations", [] {
        const auto syntax=[](const std::string& expression,bool add_field=false) {
            bolt::Program p;
            bolt::append_memory_source(p,"namespace Model; public class Team { public: int Value; int Values; "
                "int Pick(int x){return x+Value;} int Only(int n){return n;} } public class Cell<T>{public: T Item; T Current {get{return Item;}}}", "Team.bolt");
            bolt::append_memory_source(p,std::string("import Model; public class Bench { public: ")+(add_field?"int Added; ":"")+
                "int A(Team t,int x){\n#ifdef UNRELATED_BRANCH\n } not active { \n#endif\nint n=t.Pick(++x); int changed=(x+=n); return "+
                expression+";}\n#ifdef EXTRA_FIELD\nint Extra;\n#endif\nint B(Team t,int x){return t.Pick(x)+Late;} int Late; "
                "int Score {get;set;} int Total {get{return Late;}} int Read(Cell<int> c){return c.Current;} }", "Bench.bolt");
            bolt::append_memory_source(p,"import Console; public class Other { public: void Log(){ Print(2); } "
                "int Read(Bench b){return b.Late+b.Score+b.Total;} } public class NumberBox {public: implicit int(){return 7;} "
                "static NumberBox Make(){NumberBox box;return box;} }", "Other.bolt");
            return p;
        };
        auto prior=syntax("t.Pick(n)");
        bolt::analyze(prior,false);
        std::shared_ptr<bolt::editor_check::State> state;
        auto rebind=[&](const bolt::Program& fresh){
            std::deque<bolt::Program> files;
            bolt::ProjectSyntax units;
            for(const auto& file:{"Team.bolt","Bench.bolt","Other.bolt"}) {
                files.push_back(bolt::parse(fresh.sources.at(file),file));
                units.files.push_back(&files.back());
            }
            return bolt::editor_check::rebind(prior,fresh,units,state);
        };
        auto refs=[](const bolt::Program& p) {
            std::vector<std::string> result;
            for(const auto& ref:p.semantic_references)if(!ref.token.at.file.starts_with("<")) {
                auto pos=[](const auto& loc){return loc.file+":"+std::to_string(loc.offset)+":"+
                    std::to_string(loc.line)+":"+std::to_string(loc.column);};
                result.push_back(pos(ref.token.at)+" "+ref.symbol+" "+pos(ref.declaration));
            }
            std::sort(result.begin(),result.end());return result;
        };
        auto* untouched=prior.find_class("Other")->methods.front().body.get();
        for(const std::string expr:{"t.Value","t.\nValues","t.Pick(n)","changed+x"}) {
            auto fresh=syntax(expr);
            check(rebind(fresh),"ordinary body edit fell back for "+expr);
            check(untouched==prior.find_class("Other")->methods.front().body.get(),"unmodified complex helper was rebound");
            bolt::analyze(fresh,false);
            check(refs(prior)==refs(fresh),"incremental reference locations differ after "+expr);
            const auto& a=prior.find_class("Bench")->methods[1];const auto& b=fresh.find_class("Bench")->methods[1];
            check(a.token.at.offset==b.token.at.offset && a.body->statements[0]->token.at.line==b.body->statements[0]->token.at.line,
                  "following method body retained an old physical position");
        }
        check(rebind(syntax("changed+x")),"a batch restoring the checked text repeated the project check");
        auto conditional=syntax("changed+x\n#define EXTRA_FIELD\n");
        check(!rebind(conditional),"a directive changed a declaration outside the edited body");
        auto contract=syntax("changed+x",true);
        check(!rebind(contract),"reused a changed class contract");
        auto conversion=syntax("NumberBox.Make()");
        check(!rebind(conversion),"accepted an implicit conversion as an ordinary scalar return");
        bolt::analyze(conversion,false); // The complete compiler binds the generated conversion call.
        prior=syntax("t.Only(n)");
        bolt::analyze(prior,false);
        state.reset();
        check(rebind(syntax("t.Only(changed)")),"an existing call in the edited suffix fell back");
        check(!rebind(syntax("n")),"removing the only call retained obsolete reachability");
    });
    const std::string variant = "enum E { Empty, Value(int n), Pair(int a, int b) } ";
    rejects("payload-enum-missing-case", variant + wrap("switch(E.Empty){case E.Empty:break;case E.Pair:break;}"), "missing case 'Value'");
    rejects("payload-enum-duplicate-case", variant + wrap("switch(E.Empty){case E.Value:break;case E.Value(let n):break;default:break;}"), "duplicate case");
    rejects("payload-enum-pattern-arity", variant + wrap("switch(E.Empty){case E.Pair(let n):break;default:break;}"), "expects 2 payload bindings");
    rejects("payload-enum-wrong-owner", variant + "enum F { Empty, Value(int n) } " + wrap("switch(E.Empty){case F.Value(let n):break;default:break;}"), "does not belong");
    rejects("payload-enum-unknown-case", variant + wrap("switch(E.Empty){case E.Other:break;default:break;}"), "unknown case");
    rejects("payload-enum-binding-scope", variant + wrap("switch(E.Empty){case E.Value(let n):break;default:break;} Print(n);"), "unknown identifier");
    rejects("payload-enum-duplicate-binding", variant + wrap("switch(E.Empty){case E.Pair(let n,let n):break;default:break;}"), "duplicate local");
    rejects("payload-enum-shared-bindings", variant + wrap("switch(E.Empty){case E.Empty:case E.Value(let n):break;default:break;}"), "requires its own branch");
    rejects("payload-enum-readonly-binding", variant + wrap("switch(E.Empty){case E.Value(let n):n++;break;default:break;}"), "const value");
    rejects("payload-enum-reference", "enum E { A, B(int& borrowed) } " + wrap(""), "storable values");
    rejects("payload-enum-no-unit-default", "enum E { A(string a), B(string b) } " + wrap("E empty;"), "construct an enum case explicitly");
    rejects("payload-enum-duplicate-member", "enum E { A, A(int n) } " + wrap(""), "duplicate enum case");
    rejects("payload-enum-explicit-tag", "enum E { A = 4, B(int n) } " + wrap(""), "cannot specify integer values");
    for(const auto& feature:iteration_cases) {
        if(*feature.error)rejects(feature.name,feature.source,feature.error);
        else if(!feature.interpret)test(feature.name,[&]{(void)bolt::compile_source(feature.source,"iteration.bolt");});
        else test(feature.name,[&]{const auto actual=run(feature.source);check(actual==feature.expected,"expected ["+std::string(feature.expected)+"], got ["+actual+"]");});
    }
    test("interpreter-explicit-byte-comparison-needs-native-code", [] {
        for(const char* owner : {"Bolt.Runtime.ByteComparison", "Bolt.Runtime.MemoryOps"}) {
            auto source = wrap("byte a=1,b=2; Print(" + std::string(owner) + ".Compare(&a,&b,1ul));");
            auto program = bolt::compile_source(source, "bytes.bolt", true, {"Linux","X64","Debug",{}});
            check(bolt::interpreter_requirement(program) == "raw pointer indexing or reinterpretation",
                  "explicit byte comparison bypassed the interpreter capability check");
        }
    });
    for(const auto& feature:extension_method_cases) {
        if(*feature.error)rejects(feature.name,feature.source,feature.error);
        else test(feature.name,[&]{const auto actual=run(feature.source);check(actual==feature.expected,"expected ["+std::string(feature.expected)+"], got ["+actual+"]");});
    }
    for(const auto& feature:variadic_generic_cases) {
        if(*feature.error)rejects(feature.name,feature.source,feature.error);
        else test(feature.name,[&]{const auto actual=run(feature.source);check(actual==feature.expected,"expected ["+std::string(feature.expected)+"], got ["+actual+"]");});
    }
    test("pointer-address-output",[]{check(correct_pointer_output(run(pointer_output_source)),"pointer addresses/value/reference formatting mismatch");});
    for(const auto& feature:sizeof_formatting_cases) {
        if(*feature.error)rejects(feature.name,feature.source,feature.error);
        else test(feature.name,[&]{const auto actual=run(feature.source);check(actual==feature.expected,"expected ["+std::string(feature.expected)+"], got ["+actual+"]");});
    }
    for(const auto& feature:numeric_parsing_cases()) {
        if(!feature.error.empty())rejects(feature.name,feature.source,feature.error,feature.execute);
        else test(feature.name,[&]{
            const auto actual=run(feature.source);
            check(actual==feature.expected,"expected ["+feature.expected+"], got ["+actual+"]");
        });
    }
    test("cpp-arena-owned-storage", [] { bolt::tests::verify_cpp_arena_ownership(); });
    test("interpreter-arena-owned-storage", [] { bolt::tests::verify_value_arena_ownership(); });
    test("interpreter-arena-lifecycle", [] { bolt::tests::verify_value_arena_lifecycle(); });
    test("arena-front-end", [] {
        auto program=bolt::compile_source(R"(
            T* MakeIn<T>(Arena& destination,T value){return new(destination) T(value);}
            static class Program {public:void Main(){
                Arena work=Arena.Fixed(4096);
                var growing=Arena.Growable(1024,8192);
                int* value=MakeIn(work,7);
                ulong used=work.UsedBytes;
                ulong capacity=work.CapacityBytes;
                ulong peak=work.PeakBytes;
                ulong limit=work.LimitBytes;
                work.Reset();work.Dispose();
            }}
        )", "arena-front-end.bolt");
        auto* global=program.find_class("@Global");
        check(global!=nullptr,"generic arena helper was not parsed");
        bool placement=false;
        for(const auto& method:global->methods)if(method.is_specialization&&method.name=="MakeIn") {
            const auto& expression=*method.body->statements[0]->expression;
            placement=expression.arena&&expression.arena->type=="Arena"&&expression.text=="int";
        }
        check(placement,"generic cloning/substitution lost the arena receiver");
    });
    test("arena-borrowed-pointer-field-can-escape", [] {
        (void)bolt::compile_source(R"(
            class Holder {public:int* Borrowed;}
            int* Extract(int* external){Arena work=Arena.Fixed(4096);Holder* holder=new(work) Holder();holder->Borrowed=external;return holder->Borrowed;}
            static class Program {public:void Main(){}}
        )", "arena-borrowed-field.bolt");
    });
    rejects("arena-default-owner",wrap("Arena work;"),"direct initialization");
    rejects("arena-copy-owner",wrap("Arena work=Arena.Fixed(4096);Arena copy=work;"),"cannot assign");
    rejects("arena-cast-owner",wrap("Arena work=Arena.Fixed(4096);Arena copy=(Arena)work;"),"cannot be cast or copied");
    rejects("arena-bitcast-owner",wrap("Arena work=Reinterpret<Arena>(0ul);"),"equally sized");
    rejects("arena-inferred-copy-owner",wrap("Arena work=Arena.Fixed(4096);var copy=work;"),"cannot assign");
    rejects("arena-assign-owner",wrap("Arena work=Arena.Fixed(4096);work=work;"),"cannot be copied");
    rejects("arena-temporary-factory",wrap("Arena.Fixed(4096);"),"direct initialization");
    rejects("arena-nested-factory",wrap("Arena work=(Arena.Fixed(4096),Arena.Fixed(8192));"),"direct initialization");
    rejects("arena-noninteger-budget",wrap("Arena work=Arena.Fixed(2.5);"),"must be an integer");
    rejects("arena-local-borrow",wrap("Arena work=Arena.Fixed(4096);Arena& alias=work;"),"only as method parameters");
    rejects("arena-pointer-owner",wrap("Arena* work;"),"cannot be pointer targets");
    rejects("arena-address-owner",wrap("Arena work=Arena.Fixed(4096);var address=&work;"),"cannot be copied or addressed");
    rejects("arena-array-owner",wrap("Arena[] work;"),"cannot be pointer targets or array elements");
    rejects("arena-new-owner",wrap("var work=new Arena();"),"directly initialized as local variables");
    rejects("arena-placement-array",wrap("Arena work=Arena.Fixed(4096);var values=new(work) int[4];"),"placement array allocation");
    rejects("arena-placement-nonowner",wrap("int work=4096;var value=new(work) int();"),"requires a mutable Arena");
    rejects("arena-const-mutation",wrap("const Arena work=Arena.Fixed(4096);work.Reset();"),"const Arena");
    rejects("arena-value-parameter","void Use(Arena work){} "+wrap(""),"must borrow an owner");
    rejects("arena-value-return","Arena Make(){return Arena.Fixed(4096);} "+wrap(""),"cannot be returned");
    rejects("arena-borrow-return","Arena& Borrow(Arena& work){return work;} "+wrap(""),"cannot be returned");
    rejects("arena-factory-argument","void Use(Arena& work){} "+wrap("Use(Arena.Fixed(4096));"),"direct initialization");
    rejects("arena-field-owner","class Holder {public:Arena Work;} "+wrap(""),"cannot be stored in fields");
    rejects("arena-collection-owner","import System.Collections.Generic\n"+wrap("List<Arena> values;"),"cannot be collection elements");
    rejects("arena-local-pointer-return","int* Escape(){Arena work=Arena.Fixed(4096);int* value=new(work) int(7);return value;} "+wrap(""),"into a local Arena");
    rejects("arena-local-reference-return","int& Escape(){Arena work=Arena.Fixed(4096);int* value=new(work) int(7);return *value;} "+wrap(""),"into a local Arena");
    output("hello", "Console.WriteLine(\"Hello World!\");", "Hello World!\n");
    test("read-line", [] { check(run(wrap("Console.WriteLine(Console.ReadLine());"), "Bolt\n") == "Bolt\n", "input mismatch"); });
    test("var-preserves-resolved-namespace", [] {
        auto program=bolt::parse(R"(
            import System.Collections.Generic
            class Item {public:int X;Item(int value){X=value;}}
            static class Factory {public:
                Item Make(){return Item(7);}
                Item[] MakeArray(){return {Item(8)};}
                List<Item> MakeList(){List<Item> values;values.Add(Item(9));return values;}
            }
        )", "inferred-global.bolt");
        auto consumer=bolt::parse(R"(
            namespace Client;
            class Item {public:int Other;}
            static class Program {public:void Main(){
                var item=Factory.Make();var array=Factory.MakeArray();var list=Factory.MakeList();
                Print(item.X+","+array[0].X+","+list[0].X);
            }}
        )", "inferred-consumer.bolt");
        for(auto& c:consumer.classes)program.classes.push_back(std::move(c));
        program.sources.insert(consumer.sources.begin(),consumer.sources.end());
        bolt::analyze(program);
        std::istringstream in;std::ostringstream out;
        bolt::Runtime runtime(std::move(program),{},&in,&out);
        check(runtime.run()==0&&out.str()=="7,8,9\n","var re-resolved a canonical initializer type in the caller's namespace");
    });
    output("utf8-and-escape", "Console.WriteLine(\"Bolt: \\t\\\"hi\\\"\\n\");", "Bolt: \t\"hi\"\n\n");
    test("portable-filesystem-uses-target-libc", [] {
        const auto source = R"(
            import System.IO
            static class Program { public: int Main() {
                File.WriteAllText("input","hello"); File.AppendAllText("input","!");
                Directory.Create("dir"); File.Copy("input","dir/copy"); File.Move("dir/copy","dir/moved");
                int n=Directory.GetFiles("dir").Length; Directory.Delete("dir",true);
                return n+File.ReadAllBytes("input").Length+(int)File.GetLength("input");
            } })";
        for (const auto& [platform, arch] : std::vector<std::pair<std::string,std::string>>{
                {"Android","ARM32"}, {"IOS","ARM64"}, {"Web","WASM64"}}) {
            const auto program = bolt::compile_source(source,"portable-filesystem.bolt",true,
                {platform,arch,"Release",{{"BoltCppCompatibility",true}}});
            const auto code = bolt::emit_cpp(program);
            for (const auto* symbol : {"::bolt_posix_file_open","::bolt_posix_file_stat","::bolt_posix_file_read","::bolt_posix_file_write",
                                       "::bolt_posix_file_stat_at","::bolt_posix_open_directory_at","::readdir","BOLT_FS_NAME_OFFSET","::unlinkat","::close"})
                check(code.find(symbol) != code.npos, platform + " missing file operation " + symbol);
            for (const auto* bridge : {"bolt::library::FileStream","bolt::platform::WriterLease","bolt::platform::DirectoryOps",
                                       "bolt::platform::FileOps","bolt::platform::DirectoryEntry"})
                check(code.find(bridge) == code.npos, platform + " filesystem still uses " + bridge);
            if (platform=="Web")
                check(code.find("BOLT_FS_RESERVE_FILE")!=code.npos && code.find("::linkat")==code.npos,
                      "Web file moves require hard-link support");
        }
    });
    test("portable-ecs-runs-source-registry-and-callbacks", [] {
        const auto source=R"(
            import Ecs
            struct Position { public: int X; }
            class Observer { public: void OnAdd(Registry& r, Entity e, Position& p) { p.X=7; } }
            static class Program {public: int Main(){
                Registry r; Observer observer; r.OnAdd<Position>().ConnectRef(observer);
                Entity e=r.Create<Position>();
                for(row : r.Query<Position>().Stable()) row.Get<Position>().X++;
                return r.Get<Position>(e).X;
            }})";
        for(const auto& [platform,arch] : std::vector<std::pair<std::string,std::string>>{
                {"Android","ARM32"},{"Android","X86"},{"Android","ARM64"},{"Android","X64"},
                {"IOS","ARM64"},{"IOS","X64"},{"Web","WASM64"}}) {
            const auto program=bolt::compile_source(source,"portable-ecs.bolt",true,
                {platform,arch,"Release",{{"BoltCppCompatibility",true}}});
            const auto code=bolt::emit_mobile_cpp(program);
            check(code.find("bolt::library::ecs::")==code.npos && code.find("bM_GetEnumerator")!=code.npos &&
                  code.find("bM_Publish")!=code.npos && code.find("return bolt_ecs_world_counter;")!=code.npos,
                  platform+" must export the source ECS query, signal and shared world identities");
        }
    });
    test("portable-workers-use-source-execution-context", [] {
        const auto source=R"(
            import System.Threading
            import System.Threading.Tasks
            class Job {public: void Run() {} }
            static class Program {public:
                static async Task<int> Answer() {return 42;}
                static int Main() {Thread worker=Thread.Start(Job());worker.Join();return Answer().Result;}
            })";
        for(const auto& [platform,arch] : std::vector<std::pair<std::string,std::string>>{
                {"Android","ARM32"},{"Android","X86"},{"Android","ARM64"},{"Android","X64"},
                {"IOS","ARM64"},{"IOS","X64"},{"Web","WASM64"}}) {
            const auto program=bolt::compile_source(source,"portable-worker.bolt",true,
                {platform,arch,"Release",{{"BoltCppCompatibility",true}}});
            const auto* memory=program.find_class("Bolt.Runtime.ExecutionMemory");
            check(memory && !memory->is_native,platform+" still requires a hosted execution context");
            const auto code=bolt::emit_mobile_cpp(program);
            for(const auto* token:{"&bolt::portable_threads::active","::pthread_create","::pthread_join",
                                   "bolt::native::erased_descriptor<","bM_RunEntry","bM_Activate",
                                   "sizeof(bC_Bolt_x2e_Runtime_x2e_WorkerRegistry) == 16",
                                   "alignof(bC_Bolt_x2e_Runtime_x2e_WorkerRegistry) == 8"})
                check(code.find(token)!=code.npos,platform+" missing exported thread operation "+token);
            for(const auto* token:{"HostedIntrinsics.hpp","bolt::platform::ExecutionMemory","b_handler = b_arg0"})
                check(code.find(token)==code.npos,platform+" retained a hosted worker adapter "+token);
        }
    });
    test("portable-streams-use-target-file-offsets-without-workers", [] {
        const auto source = R"(
            import System.IO
            static class Program { public: int Main() {
                FileStream file = File.OpenRead("input");
                MemoryStream out;
                file.CopyTo(out);
                out.SetLength(file.Length);
                file.Seek(0);
                return out.ToArray().Length;
            } })";
        for (const auto& [platform, arch] : std::vector<std::pair<std::string,std::string>>{
                {"Android","ARM32"}, {"IOS","ARM64"}, {"Web","WASM64"}}) {
            const auto program=bolt::compile_source(source,"mobile-stream.bolt",true,
                {platform,arch,"Release",{{"BoltCppCompatibility",true}}});
            const auto code=bolt::emit_cpp(program);
            for (const auto* symbol : {"::bolt_posix_stream_seek", "::bolt_posix_stream_resize", "::bolt_posix_file_stat"})
                check(code.find(symbol)!=code.npos,std::string("missing target file ABI operation ")+symbol);
            for (const auto* old : {"bolt::library::FileStream", "bolt::library::MemoryStream", "#define BOLT_GENERATED_USES_THREADS"})
                check(code.find(old)==code.npos,std::string("stream-only build contains ")+old);
        }
    });
    test("cpp-export-uses-bolt-string-methods", [] {
        const auto program = bolt::compile_source(wrap(R"(
            string value = "a\0ß";
            value += 'é';
            for (char scalar : value) if (scalar == 'ß') break;
            Print(value.Substring(1).ToUpper().Replace('S', 's').Length);
            Print(value[0] == 'a' && value != "");
            Print(value.ByteLength + string.Empty.Length);
        )"));
        check(std::none_of(program.cpp_features.begin(), program.cpp_features.end(),
                           [](const auto& feature) { return feature.starts_with("Unicode string"); }),
              "ordinary string operations still request C++");
        const auto code = bolt::emit_cpp(program);
        check(code.find("<bolt-stdlib>/System/PortableStrings.bolt") != code.npos, "missing Bolt string implementation");
        for (const auto* helper : {"bolt::library::Strings::", "bolt::platform::NativeString::", "bolt::unicode::at(", "bolt::unicode::length("})
            check(code.find(helper) == code.npos, std::string("export still calls ") + helper);
    });
    test("cpp-export-uses-bolt-streams-and-filesystem", [] {
        bolt::PreprocessorOptions target{"Linux","X64","Debug",{{"BoltCppCompatibility",true}}};
        const auto program=bolt::compile_source(R"(
            import System.IO
            static class Program { public: int Main(string[] args) {
                Directory.Create(args[0]);
                string path=Path.Combine(args[0],"data");
                FileStream file=File.Create(path);
                BinaryWriter writer=BinaryWriter(file,true);
                writer.Write<int>(42); writer.Close(); file.Seek(0);
                BinaryReader reader=BinaryReader(file,true);
                MemoryStream memory; file.CopyTo(memory);
                file.Seek(0); int value=reader.ReadInt(); file.Close();
                return value+Directory.GetFiles(args[0]).Length;
            } })","cpp-io.bolt",true,target);
        const auto code=bolt::emit_cpp(program);
        for (const auto* target : {"::openat","::read","::write","::readdir","::closedir"})
            check(code.find(target)!=code.npos,std::string("missing platform call ")+target);
        for (const auto* old : {"bolt::library::Stream","bolt::library::FileStream","bolt::library::MemoryStream",
                                "bolt::library::BinaryReader","bolt::library::BinaryWriter","bolt::platform::FileOps",
                                "bolt::platform::DirectoryOps","bolt::platform::WriterLease"})
            check(code.find(old)==code.npos,std::string("export still uses ")+old);
    });
    test("interpreted-source-strings", [] {
        const auto source = wrap(R"(
            string text = "ß💡İ";
            string* receiver = &text;
            Print(receiver->ToUpper().Replace("SS","é").Substring(0,2));
            Print(text.ToLower().ToCharArray().Length);
            string[] words = "é\0//ß".Split('/');
            Print(string.Join("|",words).IndexOf('ß'));
            string[] nested = {"a"};
            Print(Bolt.Runtime.Values.Hash<string[]>(nested)==7402174389321949285ul);
            byte[] truncated = {226,130};
            try { string.FromUtf8(truncated); }
            catch (ArgumentException& e) { Print(e.Message); Print(e.SourceFile); }
        )");
        check(run(source) == "é💡\n4\n4\ntrue\ninvalid UTF-8 text\ntest.bolt\n",
              "interpreted overloads, nested string hashing or UTF-8 diagnostics changed");
        auto budgeted=bolt::compile_source("static class Program { public: int Main(){ return \"ßKStraße\".ToUpper().Length; } }");
        bolt::Runtime runtime(std::move(budgeted), {32,1,16});
        check(runtime.run()==10,"source string helpers spent caller instructions or recursion depth");
    });
    test("interpreter-raw-string-storage-needs-native-code", [] {
        auto source=wrap("string text=\"x\"; ulong size=0ul; Bolt.Runtime.NativeString.Bytes(text,size);");
        check(bolt::interpreter_requirement(bolt::compile_source(source))=="raw string storage",
              "an unsupported raw UTF-8 storage pointer escaped into the interpreter");
    });
    test("atomic-word-functions-in-interpreter", [] {
        const auto source=wrap(R"(
            ulong word=ulong.MaxValue;
            Print(Bolt.Runtime.AtomicOps.Add(word,2ul)==ulong.MaxValue);
            Print(Bolt.Runtime.AtomicOps.Cas(word,3ul,10ul));
            Print(Bolt.Runtime.AtomicOps.Cas(word,1ul,10ul));
            Print(Bolt.Runtime.AtomicOps.Exchange(word,23ul));
            Print(Bolt.Runtime.AtomicOps.Load(word));
        )");
        check(run(source)=="true\n1\n1\n10\n23\n","word atomics changed their return or wrap semantics");
    });
    test("portable-delete-checks-owners-created-by-other-modules", [] {
        const auto source=R"(
            [Native("foreign_value")] extern "C" int* ForeignValue();
            static class Program {public: int Main(){ delete ForeignValue(); return 0; } }
        )";
        for(const auto& [platform,arch]:std::vector<std::pair<std::string,std::string>>{
                {"Android","ARM32"},{"IOS","ARM64"},{"Web","WASM64"}}){
            const auto program=bolt::compile_source(source,"separate-delete.bolt",true,
                {platform,arch,"Release",{{"BoltCppCompatibility",true}}});
            const auto code=bolt::emit_cpp(program);
            check(code.find("bolt::portable_ownership::checked_delete(")!=code.npos &&
                  code.find("return bolt::portable_ownership::heads;")!=code.npos &&
                  code.find("return bolt::portable_ownership::gates;")!=code.npos,
                  platform+" module with only delete cannot check ownership registered elsewhere");
        }
    });
    test("portable-typed-arena-uses-bolt-policy", [] {
        const auto source=R"(static class Program { public:
            void Put(Arena& region) { int* value=new(region) int(7); }
            int Main() {
                Arena region=Arena.Growable(16,64);
                Put(region);region.Reset();region.Dispose();return (int)region.PeakBytes;
            } })";
        for(const auto& [platform,arch] : std::vector<std::pair<std::string,std::string>>{
                {"Android","ARM32"},{"Android","X86"},{"IOS","ARM64"},{"Web","WASM64"}}){
            const auto program=bolt::compile_source(source,"arena-export.bolt",true,{platform,arch,"Debug",{}});
            const auto code=bolt::emit_cpp(program);
            for(const auto* name:{"class bolt_exported_arena final","return bolt_exported_arena(",
                                  "bC_Bolt_x2e_Runtime_x2e_ArenaBlocks::bM_Reserve",
                                  "bC_Bolt_x2e_Runtime_x2e_PortableArena::bM_Track",
                                  "bC_Bolt_x2e_Runtime_x2e_PortableArena::bM_Action",
                                  "std::numeric_limits<std::uintptr_t>::max()"})
                check(code.find(name)!=code.npos,platform+" missing generated arena operation "+name);
            check(code.find("return bolt::memory::Arena(")==code.npos,platform+" uses the SDK arena factory");
        }
    });
    test("portable-console-uses-libc-and-retains-interpreter-streams", [] {
        const auto source=wrap("Console.Clear(); Console.Write(\">\"); Console.WriteLine(Console.ReadLine());");
        for(const auto& [platform,arch]:std::vector<std::pair<std::string,std::string>>{
                {"Android","ARM32"},{"Android","X86"},{"Android","ARM64"},{"IOS","ARM64"},{"Web","WASM64"}}){
            auto program=bolt::compile_source(source,"portable-console.bolt",true,{platform,arch,"Release",{}});
            const auto code=bolt::emit_cpp(program);
            for(const char* name:{"::bolt_console_fwrite","::getchar","::fflush","::realloc",
                                    platform=="Web" ? "::bolt_web_console_clear" : "::isatty"})
                check(code.find(name)!=code.npos,platform+" console missing "+name);
            check(code.find("bolt::platform::HostConsole")==code.npos,platform+" still calls the C++ console");
            check(code.find("#define BOLT_GENERATED_USES_THREADS")==code.npos,platform+" console starts the worker runtime");
            const auto requirement=bolt::interpreter_requirement(program);
            check(requirement.empty(),platform+" console rejects interpreted streams: "+requirement);
            std::string line(300,'a');
            line.append("\0é\r",4);
            std::istringstream input(line+"\n");std::ostringstream output;
            bolt::Runtime runtime(std::move(program),{},&input,&output);
            check(runtime.run()==0 && output.str()==">"+line+"\n",platform+" console changed interpreter I/O");
        }
    });
    test("exported-memory-and-atomics-use-bolt", [] {
        const auto source = R"(
            import System.Memory
            static class Program { public: int Main() {
                Allocator allocator;
                MemoryBlock block=allocator.Allocate(8ul);
                Memory.Set(block.Data, 7, block.Length);
                ulong word=1ul;
                Bolt.Runtime.AtomicOps.Add(word, 2ul);
                Bolt.Runtime.AtomicOps.Cas(word, 3ul, 4ul);
                Bolt.Runtime.AtomicOps.Exchange(word, 9ul);
                return (int)Bolt.Runtime.AtomicOps.Load(word) + block.Read(0ul);
            } })";
        for(const auto& [platform, arch] : std::vector<std::pair<std::string,std::string>>{
                {"Linux","X64"},{"Windows","X64"},{"MacOS","ARM64"},{"FreeBSD","X64"},
                {"Android","ARM32"},{"IOS","ARM64"},{"Web","WASM64"}}) {
            const auto program=bolt::compile_source(source,"exported-memory.bolt",true,
                {platform,arch,"Release",{{"BoltCppCompatibility",true}}});
            const auto code=bolt::emit_cpp(program);
            for(const auto* symbol:{"std::atomic_ref<std::uint64_t>", "location.load()", "location.fetch_add(",
                                     "location.exchange(", "location.compare_exchange_strong("})
                check(code.find(symbol)!=code.npos,platform+" missing atomic operation "+symbol);
            for(const auto* bridge:{"bolt::platform::AtomicOps","bolt::system::Allocator","bolt::system::MemoryBlock","bolt::system::MemoryOps"})
                check(code.find(bridge)==code.npos,platform+" still uses "+bridge);
        }
    });
    test("embedded-null", [] { check(run(wrap("Console.Write(\"a\\0b\");")) == std::string("a\0b",3), "NUL was lost"); });
    output("runtime-statements", "Runtime.Execute(\"int n=3; Console.WriteLine(n*7);\");", "21\n");
    output("runtime-program", "Console.WriteLine(Runtime.ExecuteProgram(\"static class Program {public: int Main(){return 42;}}\"));", "42\n");
    test("entry-exit-code", [] { bolt::Runtime rt(bolt::compile_source("static class Program { public: int Main(){return 7;} }")); check(rt.run()==7,"wrong exit"); });
    test("embedding-static-state", [] {
        auto p=bolt::compile_source("static class API {public: int Count=0; int Next(){return ++Count;}}", "host.bolt", false);
        bolt::Runtime runtime(std::move(p));
        check(runtime.call("API","Next").as_int()==1, "first call");
        check(runtime.call("API","Next").as_int()==2, "state not preserved");
    });
    test("embedding-instance-copy", [] {
        bolt::Runtime runtime(bolt::compile_source("class Item {public:int X;void Set(int n){X=n;}}", "host.bolt", false));
        auto a=runtime.create("Item"); auto b=a;
        runtime.call(b,"Set",{bolt::Value(std::int32_t{9})});
        check(a.object().fields.at("X").as_int()==0 && b.object().fields.at("X").as_int()==9,"copy aliases");
    });
    rejects("unknown-name",wrap("Console.WriteLine(missing);"),"unknown identifier");
    rejects("unknown-type",wrap("Number x;"),"unknown type");
    rejects("var-needs-initializer",wrap("var value;"),"initializer");
    rejects("var-cannot-infer-null",wrap("var value=null;"),"null");
    rejects("var-cannot-infer-void",wrap("var value=Console.WriteLine(1);"),"expected a value");
    rejects("var-cannot-infer-type","class Item {} "+wrap("var value=Item;"),"expected a value");
    rejects("var-cannot-infer-method","static class Program {public:int Value(){return 1;} void Main(){var value=Value;}}","method");
    rejects("var-cannot-infer-empty-array",wrap("var values={};"),"empty array literal");
    rejects("var-assignment-keeps-type",wrap("var value=0;value=\"text\";"),"cannot assign");
    rejects("const-var-write",wrap("const var value=1;value++;"),"const");
    rejects("var-self-initialization",wrap("var value=value;"),"unknown identifier");
    rejects("var-loop-scope",wrap("for(var i=0;i<1;i++){} Print(i);"),"unknown identifier");
    rejects("var-field","class Item {public:var Value=1;} "+wrap(""),"var");
    rejects("var-parameter","static class Program {public:void Use(var value){} void Main(){}}","var");
    rejects("var-return-type","static class Program {public:var Value(){return 1;} void Main(){}}","var");
    rejects("var-pointer-suffix",wrap("int value=1;var* pointer=&value;"),"var");
    rejects("var-reference-suffix",wrap("int value=1;var& reference=value;"),"var");
    rejects("var-array-suffix",wrap("var[] values={1,2};"),"var");
    rejects("const-write",wrap("const int x=1; x++;"),"const");
    rejects("const-needs-init",wrap("const int x;"),"initializer");
    rejects("numeric-condition",wrap("if(1){}"),"bool");
    rejects("mixed-ulong-signed",wrap("ulong a=1ul; Console.WriteLine(a+1);"),"explicit cast");
    rejects("literal-narrowing",wrap("short a=32768;"),"out of range");
    rejects("numeric-limit-write",wrap("int.MaxValue=1;"),"assignment requires");
    rejects("numeric-limit-increment",wrap("byte.MinValue++;"),"assignment requires");
    rejects("numeric-limit-compound-write",wrap("double.MaxValue-=1.0;"),"assignment requires");
    rejects("numeric-limit-address",wrap("int* value=&int.MaxValue;"),"lvalue");
    rejects("numeric-limit-reference",wrap("int& value=int.MinValue;"),"lvalue");
    rejects("numeric-limit-call",wrap("Print(int.MaxValue());"),"not callable");
    rejects("numeric-limit-unknown",wrap("Print(int.Maximum);"),"member");
    rejects("numeric-limit-bool",wrap("Print(bool.MaxValue);"),"unknown identifier");
    rejects("numeric-limit-char",wrap("Print(System.Char.MinValue);"),"unknown identifier");
    rejects("numeric-limit-string",wrap("Print(string.MinValue);"),"unknown identifier");
    rejects("numeric-limit-instance",wrap("int value=1;Print(value.MaxValue);"),"member");
    rejects("numeric-limit-arrow",wrap("Print(int->MaxValue);"),"access numeric type members with .");
    rejects("numeric-limit-narrowing",wrap("short value=int.MaxValue;"),"out of range");
    rejects("numeric-limit-enum-overflow","enum E:byte{Last=byte.MaxValue,Overflow} "+wrap(""),"out of range");
    rejects("private-field","class Item {int x;} static class Program {public:void Main(){Item x;Console.WriteLine(x.x);}}","private");
    rejects("private-method","class Item {void Secret(){}} static class Program {public:void Main(){Item x;x.Secret();}}","private");
    rejects("recursive-layout","class Item {public:Item Self;} "+wrap(""),"recursive by-value");
    rejects("static-instance","static class Item {} "+wrap("Item value;"),"static class");
    rejects("wrong-argument-count","static class Program {public:void F(int n){} void Main(){F();}}","argument count");
    rejects("bad-return","static class Program {public:int F(){if(true)return 1;} void Main(){}}","not all paths");
    rejects("missing-entry","class Item {}","entry class");
    rejects("instance-entry","class Program {public:void Main(){}}","entry must");
    rejects("break-outside-loop-or-switch",wrap("break;"),"break requires a loop or switch");
    rejects("void-field","class Item {void Value;} "+wrap(""),"unknown type");
    rejects("impure-field-init","class Item {int Value=Console.ReadLine();} "+wrap(""),"cannot assign");
    rejects("field-references","class Item {int A=1;int B=A;} "+wrap(""),"field initializers");
    rejects("float-remainder",wrap("Console.WriteLine(3.0%2);"),"requires integer");
    rejects("class-format","class Item {} "+wrap("Item x;Console.WriteLine(x);"),"IStringable<Item>");
    rejects("const-object","class Item {public:int X;} "+wrap("const Item x=Item();x.X=2;"),"const");
    rejects("unterminated-string",wrap("Console.WriteLine(\"broken);"),"unterminated string");
    rejects("unterminated-comment",wrap("/* broken"),"unterminated block comment");
    rejects("division-zero",wrap("int n=0;Console.WriteLine(1/n);"),"division by zero",true);
    rejects("overflow-add",wrap("int n=2147483647;n++;"),"overflow",true);
    rejects("overflow-multiply",wrap("long n=9223372036854775807;n*=2;"),"overflow",true);
    rejects("overflow-negate",wrap("long n=-9223372036854775808;Console.WriteLine(-n);"),"overflow",true);
    rejects("overflow-divide",wrap("long n=-9223372036854775808;Console.WriteLine(n/-1l);"),"overflow",true);
    rejects("unsigned-underflow",wrap("ulong n=0ul;n--;"),"underflow",true);
    rejects("narrowing-variable",wrap("int n=32768;short small=n;"),"out of range",true);
    rejects("float-to-ulong-boundary",wrap("double n=18446744073709551616.0;ulong v=n;"),"out of range",true);
    rejects("runtime-context-isolation",wrap("int outer=3;Runtime.Execute(\"Console.WriteLine(outer);\");"),"unknown identifier",true);
    rejects("step-budget",wrap("for(;;){}"),"budget",true,{100,128,16});
    rejects("array-allocation-step-budget",wrap("int[] values=new int[1000000];"),"budget",true,{100,128,16});
    rejects("rect-array-allocation-step-budget",wrap("int[,] values=new int[1000,1000];"),"budget",true,{100,128,16});
    test("array-allocation-within-step-budget", [] {
        bolt::ExecutionOptions options;
        options.max_steps=1000;
        check(run(wrap("int[] values=new int[3];values[2]=7;Print(values[2]);"),{},options)=="7\n",
              "ordinary array allocation exceeded its sufficient step budget");
    });
    rejects("call-depth","static class Program{public:void F(){F();}void Main(){F();}}","call-depth",true,{100000,5,16});
    rejects("nested-shared-budget",wrap("for(int i=0;i<100;i++){Runtime.Execute(\"Console.WriteLine(1);\");}"),"budget",true,{100,128,16});
    rejects("runtime-nesting-limit",wrap("Runtime.Execute(\"Runtime.Execute(\\\"Console.WriteLine(1);\\\");\");"),"nesting limit",true,{100000,128,1});
    test("checked-long-multiplication-boundaries", [] {
        using T=std::int64_t; const T lo=std::numeric_limits<T>::min();
        check(bolt::native::mul<T>(lo,1)==lo,"min*1 failed");
        check(bolt::native::mul<T>(T(-3),T(-7))==21,"negative product failed");
        try {(void)bolt::native::mul<T>(lo,T(-1));} catch(const std::runtime_error&){return;}
        throw std::runtime_error("min*-1 did not fail");
    });
    test("embedding-all-integer-constructors", [] {
        std::vector<bolt::Value> values{bolt::Value(std::int16_t{-1}), bolt::Value(std::int16_t{-2}),
            bolt::Value(std::uint8_t{255}), bolt::Value(std::uint16_t{65535}),
            bolt::Value(std::uint32_t{4294967295u})};
        check(values[0].type=="short" && values[1].type=="short" && values[2].type=="byte" &&
              values[3].type=="ushort" && values[4].type=="uint", "host value type lost");
        check(values[4].to_string()=="4294967295", "uint host value changed");
    });
    test("reject-nonfinite-host-values", [] {
        try { (void)bolt::convert_value("float", bolt::Value(std::numeric_limits<float>::infinity())); }
        catch (const std::runtime_error&) { return; }
        throw std::runtime_error("non-finite host value was accepted");
    });
    for (const auto& feature : feature_cases) {
        if (*feature.error) {
            rejects(feature.name, feature.source, feature.error, !feature.compile_error);
        } else {
            test(feature.name, [&] {
                const auto actual = run(feature.source);
                check(actual == feature.expected, "expected [" + std::string(feature.expected) + "], got [" + actual + "]");
            });
        }
    }
    for (const auto& feature : generic_constant_cases) {
        if (*feature.error) rejects(feature.name, feature.source, feature.error);
        else test(feature.name, [&] {
            const auto actual = run(feature.source);
            check(actual == feature.expected, "expected [" + std::string(feature.expected) + "], got [" + actual + "]");
        });
    }
    for (const auto& feature : this_cases) {
        if (*feature.error) rejects(feature.name, feature.source, feature.error);
        else test(feature.name, [&] {
            const auto actual = run(feature.source);
            check(actual == feature.expected, "expected [" + std::string(feature.expected) + "], got [" + actual + "]");
        });
    }
    for (const auto& feature : default_cases) {
        if (*feature.error) rejects(feature.name, feature.source, feature.error);
        else test(feature.name, [&] {
            const auto actual = run(feature.source);
            check(actual == feature.expected, "expected [" + std::string(feature.expected) + "], got [" + actual + "]");
        });
    }
    for (const auto& feature : arena_cases) {
        if (*feature.error) rejects(feature.name, feature.source, feature.error, true);
        else test(feature.name, [&] {
            const auto actual = run(feature.source);
            check(actual == feature.expected, "expected [" + std::string(feature.expected) + "], got [" + actual + "]");
        });
    }
    for (const auto& feature : rect_array_cases) {
        if (*feature.error) rejects(feature.name, feature.source, feature.error, feature.runtime_error);
        else test(feature.name, [&] {
            const auto actual = run(feature.source);
            check(actual == feature.expected, "expected [" + std::string(feature.expected) + "], got [" + actual + "]");
        });
    }
    test("this-context-diagnostic-location", [] {
        try {
            (void)bolt::compile_source("static class Program {public:void Main(){\nthis;\n}}", "this-location.bolt");
        } catch (const bolt::Error& error) {
            check(error.location.file == "this-location.bolt" && error.location.line == 2 &&
                  error.location.column == 1 && error.location.length == 4 && error.diagnostic.code == "BLT2000",
                  "this diagnostic did not identify the keyword");
            return;
        }
        throw std::runtime_error("expected this context diagnostic");
    });
    test("generic-constant-parser-keeps-relational-chain", [] {
        auto program = bolt::parse(wrap("Print(a < b > c);"));
        const auto& call = program.classes[0].methods[0].body->statements[0]->expression;
        check(call && call->kind == bolt::Expr::Kind::Call && call->args.size() == 2, "comparison call was not parsed");
        const auto& expression = *call->args[1];
        check(expression.kind == bolt::Expr::Kind::Binary && expression.text == ">", "greater-than parsed as generic arguments");
        check(expression.args[0]->kind == bolt::Expr::Kind::Binary && expression.args[0]->text == "<", "less-than parsed as generic arguments");
        check(expression.args[0]->args[0]->text == "a" && expression.args[0]->args[1]->text == "b" && expression.args[1]->text == "c", "relational operands changed");
    });
    test("nested-generic-equality-token", [] {
        const auto source = wrap("Print(Value<Box<int>>==1);");
        const std::string file = "nested-generic-equality-token.bolt";
        auto program = bolt::parse(source,file);
        const auto& call = *program.classes[0].methods[0].body->statements[0]->expression;
        const auto& equality = *call.args.at(1);
        check(equality.kind == bolt::Expr::Kind::Binary && equality.text == "==", "expected equality after nested type");
        check(equality.args.at(0)->type_args == std::vector<std::string>{"Box<int>"}, "nested type argument changed");
        const auto offset = source.find("==");
        check(equality.token.at.file == file && equality.token.at.offset == offset && equality.token.at.length == 2 &&
              equality.token.at.column == static_cast<int>(offset + 1), "wrong physical equality token span");
    });
    test("nested-interpolation-lexer-location", [] {
        const std::string file = "nested-interpolation-lexer-location.bolt";
        const auto source = wrap(R"(Print($"outer {$"inner {@}"}");)");
        try {
            (void)bolt::parse(source,file);
        } catch(const bolt::Error& error) {
            const auto offset=source.find('@');
            check(error.diagnostic.code=="BLT1001" && error.location.file==file &&
                  error.diagnostic.location.file==file && error.location.offset==offset &&
                  error.location.column==static_cast<int>(offset+1) && error.diagnostic.source_line==source,
                  "lexing error lost its physical location");
            check(std::string(error.what()).starts_with(file+":"), "lexing error lost its filename");
            return;
        }
        throw std::runtime_error("expected a lexical error in the inner interpolation");
    });
    test("json-roundtrip-nested", [] {
        using J=bolt::tooling::Json;
        auto value=J::parse(R"({"array":[1,true,null,"hello"],"n":-2.5,"object":{"key":"value"}})");
        check(value["array"].array().size()==4,"array lost");
        check(J::parse(value.dump()).dump()==value.dump(),"roundtrip differs");
    });
    test("json-unicode-and-escaping", [] {
        using J=bolt::tooling::Json;
        auto value=J::parse(R"({"s":"\uD83D\uDE00\n\t\"\\\u0000"})");
        auto round=J::parse(value.dump());
        check(round["s"].string()==value["s"].string(),"Unicode roundtrip differs");
        check(value["s"].string().size()==9,"unexpected escaped UTF-8 length");
    });
    test("json-reject-invalid-syntax", [] {
        for(const std::string text:{"", "01", "-01", "1.", "1e", "NaN", "[1,]", "{\"a\":1,}", "true false", "{\"a\":1,\"a\":2}", "1e9999"}) {
            bool threw=false;
            try {(void)bolt::tooling::Json::parse(text);}catch(const std::exception&){threw=true;}
            check(threw,"accepted invalid JSON: "+text);
        }
    });
    test("json-reject-invalid-utf8-and-surrogates", [] {
        for(const std::string text:std::vector<std::string>{"\"\\ud800\"", "\"\\udc00\"", "\"\\ud800\\u0041\"", std::string("\"\xc0\x80\""), std::string("\"\xed\xa0\x80\"")}) {
            bool threw=false;
            try {(void)bolt::tooling::Json::parse(text);}catch(const std::exception&){threw=true;}
            check(threw,"accepted invalid Unicode");
        }
    });
    test("json-depth-bound", [] {
        bool threw=false;
        try {(void)bolt::tooling::Json::parse(std::string(120,'[')+"0"+std::string(120,']'));}
        catch(const std::exception&){threw=true;}
        check(threw,"deep JSON did not hit the limit");
    });
    test("diagnostic-renderers-escape-messages", [] {
        bolt::Error error({"test name.bolt",2,3,4},"expected \"value\"\nnot control\x1b", "BLT2002");
        error.diagnostic.source_line="  value";
        auto json=bolt::tooling::Json::parse(bolt::format_diagnostics_json({error.diagnostic}));
        check(json["diagnostics"].array()[0]["location"]["column"].integer()==3,"wrong JSON location");
        auto text=bolt::format_diagnostic(error.diagnostic);
        check(text.find('\x1b')==text.npos,"terminal escape leaked");
        auto msbuild=bolt::format_diagnostic(error.diagnostic,bolt::DiagnosticFormat::MSBuild);
        check(msbuild.find("test name.bolt(2,3): error BLT2002:")==0,"wrong MSBuild prefix");
    });
    test("runtime-diagnostic-categories", [] {
        check(bolt::runtime_diagnostic({},"division by zero").code=="BLT3001","division code");
        check(bolt::runtime_diagnostic({},"array index out of range").code=="BLT3002","array code");
        check(bolt::runtime_diagnostic({},"null pointer").code=="BLT3003","null code");
        check(bolt::runtime_diagnostic({},"integer overflow").code=="BLT3004","overflow code");
    });
    test("native-diagnostic-wrapper-preserves-reference", [] {
        int original=4;
        int& result=bolt::checked_at({"test.bolt",4,5,1},[&]() -> int& {return original;});
        result=9;check(original==9,"wrapper copied reference");
    });
    test("native-diagnostic-wrapper-preserves-inner-location", [] {
        try {
            bolt::checked_at({"outer.bolt",1,1,1},[] {
                return bolt::checked_at({"inner.bolt",5,9,2},[]() -> int {throw std::runtime_error("division by zero");});
            });
        }catch(const bolt::Error& error) {
            check(error.location.file=="inner.bolt"&&error.location.line==5&&error.diagnostic.code=="BLT3001","inner source lost");
            return;
        }
        throw std::runtime_error("expected diagnostic");
    });
    test("cpp-library-guard-preserves-exception-and-location", [] {
        bool translated=false;
        try {
            bolt::library::checked({"outer.bolt",1,1,1}, [] {
                bolt::library::checked({"inner.bolt",5,9,2}, [] { throw std::runtime_error("division by zero"); });
            });
        } catch (const bolt::library::DivideByZeroException& error) {
            translated=error.SourceFile().compare("inner.bolt")==0 && error.SourceLine()==5 && error.SourceColumn()==9;
        }
        check(translated,"nested guard lost the exception type or original source");
        try {
            bolt::library::checked({"outer.bolt",1,1,1}, [] { throw bolt::Error({"foreign.bolt",7,3,1},"diagnostic"); });
        } catch (const bolt::library::SystemException& error) {
            check(error.SourceFile().compare("foreign.bolt")==0 && error.SourceLine()==7 && error.SourceColumn()==3,
                  "converted compiler diagnostic lost its location");
            return;
        }
        throw std::runtime_error("expected converted compiler diagnostic");
    });
    test("lexer-ranges-include-end-and-bom", [] {
        auto tokens=bolt::tokenize("\xef\xbb\xbfint number = 10;", "tokens.bolt");
        check(tokens[0].at.column==4&&tokens[0].at.offset==3&&tokens[0].at.length==3,"BOM byte coordinates");
        check(tokens[1].at.length==6,"identifier range");
        for(std::size_t i=1;i<tokens.size();++i)check(tokens[i].at.offset>=tokens[i-1].at.offset,"token offsets not sorted");
    });
    test("declaration-locations-identify-names", [] {
        auto p=bolt::parse("public class Apple {}\npublic enum Fruit { Banana }\nconcept Numeric<T> = Number<T>;", "names.bolt");
        check(p.classes[0].token.text=="Apple"&&p.classes[0].token.at.column==14,"class name range");
        check(p.enums[0].token.text=="Fruit"&&p.enums[0].token.at.column==13,"enum name range");
        check(p.concepts[0].token.text=="Numeric","concept name range");
    });
    std::cout << passed << " passed, " << failed << " failed\n";
    return failed == 0 ? 0 : 1;
}
