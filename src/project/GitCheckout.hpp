#pragma once
#include <bolt/Path.hpp>
#include <chrono>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__) && !(defined(__APPLE__) && TARGET_OS_IPHONE)
#include "../cli/Process.hpp"
#endif

namespace bolt::project_git {
namespace fs = std::filesystem;

inline bool commit_id(const std::string& value) {
    return (value.size() == 40 || value.size() == 64) &&
        value.find_first_not_of("0123456789abcdef") == std::string::npos;
}

inline std::string git(const fs::path& directory, const std::vector<std::string>& arguments) {
#if defined(__ANDROID__) || defined(__EMSCRIPTEN__) || (defined(__APPLE__) && TARGET_OS_IPHONE)
    throw std::runtime_error("Git dependencies require a desktop Git installation");
#else
    std::string executable = "git";
#ifdef _WIN32
    // CreateProcess with a bare name would also search the consuming project for git.exe.
    std::wstring search(GetEnvironmentVariableW(L"PATH", nullptr, 0), L'\0');
    const auto length = GetEnvironmentVariableW(L"PATH", search.data(), static_cast<DWORD>(search.size()));
    const DWORD size = length && length < search.size() ? SearchPathW(search.c_str(), L"git.exe", nullptr, 0, nullptr, nullptr) : 0;
    std::wstring found(size, L'\0');
    const DWORD chars = size ? SearchPathW(search.c_str(), L"git.exe", nullptr, size, found.data(), nullptr) : 0;
    if (!chars || chars >= size)
        throw std::runtime_error("Git dependencies require git.exe on PATH");
    found.resize(chars);
    executable = path_to_utf8(fs::path(found));
#endif
    std::vector<std::string> command{executable, "-C", path_to_utf8(directory),
        "-c", "protocol.allow=never", "-c", "protocol.https.allow=always",
        "-c", "protocol.ssh.allow=always", "-c", "protocol.file.allow=always",
        "-c", "core.hooksPath=/dev/null", "-c", "core.fsmonitor=false"};
    command.insert(command.end(), arguments.begin(), arguments.end());
    auto result = cli_process::run(command, true);
    if (result.exit_code != 0)
        throw std::runtime_error("git " + arguments.front() + " failed: " + result.error);
    while (!result.output.empty() && (result.output.back() == '\n' || result.output.back() == '\r'))
        result.output.pop_back();
    return result.output;
#endif
}

// Each operation owns a fresh staging directory, even after an interrupted restore.
struct Staging {
    fs::path path;
    explicit Staging(const fs::path& parent) {
        for (;;) {
            const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
            path = parent / ("stage-" + std::to_string(tick));
            if (fs::create_directory(path)) break;
        }
    }
    ~Staging() { std::error_code ec; fs::remove_all(path, ec); }
};

inline void verify(const fs::path& path, const std::string& commit) {
    if (fs::is_symlink(path) || fs::is_symlink(path / ".git") || !fs::is_directory(path / ".git") ||
        git(path, {"rev-parse", "--verify", "HEAD"}) != commit ||
        !git(path, {"status", "--porcelain", "--ignored", "--untracked-files=all", "--", ".",
            ":(exclude,glob)**/bin/**", ":(exclude,glob)**/obj/**", ":(exclude,glob)**/.bolt/**"}).empty())
        throw std::runtime_error("modified dependency checkout; remove its cache directory and retry: " + path_to_utf8(path));
}

inline std::string checkout(const fs::path& cache, const std::string& url,
                            const std::string& revision, const std::string& pinned) {
    if (!pinned.empty() && fs::exists(cache / pinned)) {
        verify(cache / pinned, pinned);
        return pinned;
    }
    Staging stage(cache);
    const auto repo = stage.path / "repo";
    git(stage.path, {"clone", "--no-local", "--no-checkout", "--no-recurse-submodules",
        "--template=", "--", url, "repo"});
    // A server can disallow fetching an object by ID even when a clone already
    // contains it in the history of an advertised branch.
    const auto& wanted = pinned.empty() ? revision : pinned;
    std::string commit;
    if (commit_id(wanted) || wanted == "HEAD") {
        try { commit = git(repo, {"rev-parse", "--verify", wanted + "^{commit}"}); }
        catch (const std::runtime_error&) { /* Try fetching the object explicitly below. */ }
    }
    if (commit.empty()) {
        git(repo, {"fetch", "--no-tags", "--no-recurse-submodules", "--", "origin", wanted});
        commit = git(repo, {"rev-parse", "--verify", "FETCH_HEAD^{commit}"});
    }
    if (!commit_id(commit) || (!pinned.empty() && pinned != commit))
        throw std::runtime_error("Git returned an unexpected commit for " + wanted);
    const auto destination = cache / commit;
    if (fs::exists(destination)) {
        verify(destination, commit);
    } else {
        git(repo, {"checkout", "--detach", "--no-recurse-submodules", commit});
        if (!fs::is_regular_file(repo / "bolt.proj") || fs::is_symlink(repo / "bolt.proj"))
            throw std::runtime_error("Git library requires a bolt.proj at its repository root");
        fs::rename(repo, destination);
    }
    return commit;
}
} // namespace bolt::project_git
