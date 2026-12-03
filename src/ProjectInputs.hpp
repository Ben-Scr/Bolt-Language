#pragma once
#include <bolt/Tooling.hpp>

namespace bolt {
// Source discovery is shared by validation, loading and error recovery for one
// inspection. A new inspection always observes current files and open overlays.
struct ProjectInputs {
    std::optional<project::Graph> graph;
    std::vector<std::filesystem::path> files;
};
namespace project {
// Generated test projects and recursive library builds consume the original graph's pins.
std::optional<Graph> resolve(const fs::path& input,const Overrides& overrides,const fs::path& lock_root);
}
ProjectInputs project_inputs(const std::filesystem::path& root, const SourceOverrides& overrides,
                            const std::filesystem::path& lock_root = {});
struct FailedSourceParse {
    std::string file,source,configuration;
};
// Views into the active parse-cache scope, in compiler merge order.
struct ProjectSyntax {
    std::vector<const Program*> files;
    void materialize(Program& program) const;
};
Program load_project(const ProjectInputs&, const std::filesystem::path& root,
        const SourceOverrides&, bool require_entry, bool check_semantics, const PreprocessorOptions&,
        FailedSourceParse* failed_source = nullptr, ProjectSyntax* syntax = nullptr);
void read_inspection_sources(Inspection&, const ProjectInputs&, const std::filesystem::path& root,
        const SourceOverrides&, const PreprocessorOptions&);
Inspection inspect_project(const ProjectInputs&, const std::filesystem::path& root,
        const SourceOverrides&, bool require_entry, const PreprocessorOptions&, bool collect_references = true,
        bool warn_missing_override = false, std::optional<project::CheckMode> check_mode = {}, Inspection* previous = nullptr);
}
