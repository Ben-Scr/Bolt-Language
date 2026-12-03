#include "ProjectInputs.hpp"
#include "EditorBodyCheck.hpp"
#include "semantic/Analyze.hpp"
#include "ReadSource.hpp"
#include "ParseCache.hpp"
#include <bolt/Path.hpp>
#include <bolt/Project.hpp>
#include <fstream>
#include <iterator>
#include <algorithm>
namespace bolt {
PreprocessorOptions project_preprocessor_options(const std::filesystem::path& root,const SourceOverrides& overrides,const PreprocessorOptions& requested) {
    auto options=requested;
    if(auto model=project::resolve(root,overrides)){
        if(options.configuration.empty())options.configuration=model->main.default_profile;
        for(const auto& define:model->main.defines)options.defines.try_emplace(define,true);
    }
    return normalized_preprocessor_options(std::move(options));
}
PreprocessorOptions source_preprocessor_options(const std::filesystem::path& file,const project::Graph* graph,const PreprocessorOptions& requested) {
    auto options=requested;
    if(graph) {
        const project::Model* owner=&graph->main;
        for(const auto& dependency:graph->dependencies)if(project::contains_source(dependency,file)){owner=&dependency;break;}
        if(options.configuration.empty())options.configuration=graph->main.default_profile;
        for(const auto& symbol:owner->defines)options.defines.try_emplace(symbol,true);
    }
    return normalized_preprocessor_options(std::move(options));
}
std::vector<std::filesystem::path> read_inspection_sources(Inspection& result,const std::filesystem::path& root,
        const SourceOverrides& overrides,const PreprocessorOptions& preprocessing) {
    auto inputs=project_inputs(root,overrides);
    read_inspection_sources(result,inputs,root,overrides,preprocessing);
    return std::move(inputs.files);
}
void read_inspection_sources(Inspection& result,const ProjectInputs& inputs,const std::filesystem::path& root,
        const SourceOverrides& overrides,const PreprocessorOptions& preprocessing) {
    const auto* graph=inputs.graph?&*inputs.graph:nullptr;
    result.preprocessor=source_preprocessor_options(root,graph,preprocessing);
    for(const auto& p:inputs.files) {
        const auto name=path_to_utf8(std::filesystem::weakly_canonical(std::filesystem::absolute(p)));
        std::string source;
        if(auto it=overrides.find(name);it!=overrides.end())source=it->second;
        else {std::ifstream in(p,std::ios::binary);if(!in)throw Error({name,1,1},"cannot open source file","BLT4001");source=read_source_bytes(in);}
        result.sources.insert_or_assign(name,std::move(source));
        result.source_preprocessors[name]=source_preprocessor_options(p,graph,preprocessing);
    }
}
Inspection inspect_project(const std::filesystem::path& root,const SourceOverrides& overrides,bool require_entry,const PreprocessorOptions& preprocessing) {
    try {
        return inspect_project(project_inputs(root,overrides),root,overrides,require_entry,preprocessing);
    } catch(const Error& e) { Inspection result;result.diagnostics.push_back(e.diagnostic);return result; }
    catch(const std::exception& e) { Inspection result;result.diagnostics.push_back(tooling_diagnostic(e.what()));return result; }
}
Inspection inspect_project(const ProjectInputs& inputs,const std::filesystem::path& root,const SourceOverrides& overrides,
                           bool require_entry,const PreprocessorOptions& preprocessing,bool collect_references,bool warn_missing_override,
                           std::optional<project::CheckMode> check_mode,Inspection* previous) {
    Inspection result;
    auto* cache=current_parse_cache();
    auto body_checks=cache?cache->take_body_checks(previous?previous->program.get():nullptr):nullptr;
    try {
        // The common valid edit needs only one parse. If a project fails to
        // load, collect every file's syntax errors for the editor in one pass.
        Program p;
        FailedSourceParse failed;
        ProjectSyntax syntax;
        const bool try_rebind=cache && previous && previous->program && previous->diagnostics.empty()
            && collect_references && !warn_missing_override && (!require_entry || (inputs.graph && inputs.graph->main.kind!="executable"));
        try { p=load_project(inputs,root,overrides,require_entry,false,preprocessing,&failed,try_rebind?&syntax:nullptr); }
        catch(const Error& first) {
            read_inspection_sources(result,inputs,root,overrides,preprocessing);
            for(const auto& file:inputs.files) {
                const auto name=path_to_utf8(std::filesystem::weakly_canonical(std::filesystem::absolute(file)));
                const auto& source=result.sources.at(name);
                const auto& options=result.source_preprocessors.at(name);
                // Preserve project diagnostic order and avoid parsing the exact
                // same broken buffer twice. Disk inputs can change between reads.
                if(name==failed.file&&source==failed.source&&preprocessor_identity(options)==failed.configuration){
                    result.diagnostics.push_back(first.diagnostic);
                    continue;
                }
                try { validate_syntax(source,name,options); }
                catch(const Error& error){result.diagnostics.push_back(error.diagnostic);}
            }
            if(result.diagnostics.empty())result.diagnostics.push_back(first.diagnostic);
            return result;
        }
        result.preprocessor=p.preprocessor;
        result.sources=p.sources;
        result.source_preprocessors=p.source_preprocessors;
        // Retain a partially analyzed AST for declarations / coloring when possible.
        result.program=std::make_unique<Program>(std::move(p));
        try {
            const bool needs_entry = require_entry && !result.program->library_mode;
            bool rebound=false;
            if(try_rebind) {
                try {rebound=editor_check::rebind(*previous->program,*result.program,syntax,body_checks);}
                catch(const Error&) { /* Full analysis supplies the original error and partial tree. */ }
            }
            if(rebound) {
                result.program=std::move(previous->program);
                if(cache){
                    cache->remember_body_checks(result.program.get(),std::move(body_checks));
                    cache->reuse_standard_library();
                }
            } else {
                syntax.materialize(*result.program);
                analyze_program(*result.program,needs_entry,collect_references,warn_missing_override?&result.diagnostics:nullptr);
            }
            const auto mode=check_mode.value_or(inputs.graph?inputs.graph->main.check_mode:project::CheckMode::Portable);
            if(mode==project::CheckMode::Interpreter) {
                const auto requirement=interpreter_requirement(*result.program);
                if(!requirement.empty()) {
                    auto diagnostic=tooling_diagnostic("--runtime does not support "+requirement);
                    diagnostic.hint="Use native 'bolt run .' to run this program.";
                    // This is a whole-program requirement. Anchor it to the checked
                    // project's own source so editor clients can publish it.
                    const auto& files=inputs.graph?inputs.graph->main.sources:inputs.files;
                    if(!files.empty())diagnostic.location.file=path_to_utf8(files.front());
                    if(auto source=result.sources.find(diagnostic.location.file);source!=result.sources.end())
                        attach_source(diagnostic,source->second);
                    result.diagnostics.push_back(std::move(diagnostic));
                }
            }
        }
        catch(const Error& e){result.diagnostics.push_back(e.diagnostic);}
    } catch(Error& e) { result.diagnostics.push_back(e.diagnostic); }
    catch(const std::exception& e) { result.diagnostics.push_back(tooling_diagnostic(e.what())); }
    return result;
}
}
