#include <bolt/Frontend.hpp>
#include "ParseCache.hpp"
#include <algorithm>
#include <deque>
#include <span>
#ifndef __EMSCRIPTEN__
#include <future>
#include <thread>
#endif

namespace bolt {
namespace {
struct LibrarySource {
    const char* filename;
    std::string_view text;
    template<std::size_t N>
    constexpr LibrarySource(const char* name,const char (&source)[N]) : filename(name),text(source,N-1) {}
};
constexpr LibrarySource sources[] = {
#include "stdlib/Embedded.inc"
};

void append_library(Program& program, Program&& library) {
    for(auto& type:library.source_types)program.source_types.push_back(std::move(type));
    for(auto& c:library.classes)program.classes.push_back(std::move(c));
    for(auto& e:library.enums)program.enums.push_back(std::move(e));
    for(auto& c:library.concepts)program.concepts.push_back(std::move(c));
    program.sources.merge(library.sources);
    program.active_sources.merge(library.active_sources);
    program.source_preprocessors.merge(library.source_preprocessors);
}

void parse_libraries(Program& program) {
    const std::span<const LibrarySource> files(sources);
    const ParseCache* cached = nullptr;
#ifndef __EMSCRIPTEN__
    const auto workers = std::min(4u, std::thread::hardware_concurrency());
    if (workers > 1) cached = current_parse_cache();
#endif
    // Keep lookup, configuration checks and transactional cache writes on the
    // owning thread. The workers only copy immutable trees after this pass.
    if (cached) {
        for (const auto& file : files)
            validate_syntax(file.text, file.filename, program.preprocessor);
    }
    auto parse_file = [&options = program.preprocessor, cached](const LibrarySource& file) {
        if (cached) return copy_syntax_tree(*cached->syntax(file.filename));
        return parse(file.text, file.filename, options);
    };
    auto append_files = [&](std::span<const LibrarySource> batch) {
        for (const auto& file : batch) append_library(program, parse_file(file));
    };
#ifndef __EMSCRIPTEN__
    if (workers > 1) {
        // Parsing cost follows source size more closely than file count.
        // Keep contiguous batches so merge order and diagnostics stay stable.
        std::size_t total_bytes = 0;
        for (const auto& file : files) total_bytes += file.text.size();
        std::size_t end = 0, bytes = 0, first_end = 0;
        std::vector<std::future<std::deque<Program>>> pending;
        for (unsigned worker = 0; worker < workers; ++worker) {
            const auto start = end;
            const auto target = total_bytes * (worker + 1) / workers;
            while (end < files.size() && (worker + 1 == workers ||
                   bytes + files[end].text.size() / 2 < target)) {
                bytes += files[end++].text.size();
            }
            if (worker == 0) { first_end = end; continue; }
            if (end == start) continue;
            auto batch = files.subspan(start, end - start);
            pending.push_back(std::async([batch, parse_file] {
                std::deque<Program> parsed;
                for (const auto& file : batch) parsed.push_back(parse_file(file));
                return parsed;
            }));
        }
        append_files(files.first(first_end));
        for (auto& result : pending)
            for (auto& library : result.get()) append_library(program, std::move(library));
        return;
    }
#endif
    append_files(files);
}
}
void add_standard_library(Program& program) {
    if(program.standard_library_loaded)return;
    parse_libraries(program);
    program.standard_library_loaded=true;
    if(program.prelude_enabled) {
        program.implicit_static_imports.push_back("System.ConsoleHelpers");
        program.implicit_static_imports.push_back("System.Process");
    }
}
}
