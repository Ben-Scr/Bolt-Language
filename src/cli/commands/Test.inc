// Generated from Test.bolt.
R"BOLT_LIB(import System
import System.IO
import System.Collections.Generic
import System.Diagnostics
import System.Security.Cryptography
import System.Text.Json
import System.Threading

// These fields are the subset of "bolt project info" used by the test build.
[Reflect]
class TestLanguage {
public:
    bool prelude;
    string[] defines;
}
[Reflect]
class TestDependency {
public:
    string project_file;
}
[Reflect]
class TestNative {
public:
    string[] include_dirs, library_dirs, runtime_dirs, libraries;
}
[Reflect]
class TestProfile {
public:
    string optimization;
    bool debug_info;
}
[Reflect]
class TestProfiles {
public:
    TestProfile Debug, Release;
}
[Reflect]
class TestProject {
public:
    string root, kind, project_file, profile;
    string[] sources, source_roots;
    TestLanguage language;
    TestProfiles profiles;
    TestDependency[] dependencies;
    TestNative native;
}

public static class Program {
private:
    string Quote(string value) {
        return Json.Serialize<string>(value);
    }

    string Strings(const string[]& values) {
        return Json.Serialize<string[]>(values);
    }

    bool Identifier(string name) {
        if (name.Length == 0) return false;
        for (int i = 0; i < name.Length; i++) {
            char c = name[i];
            if (!(c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (i > 0 && c >= '0' && c <= '9'))) return false;
        }
        return true;
    }

    int Execute(string program, string[] arguments, string directory, string[] environment = []) {
        Process child = Process.Start(program, arguments, directory, false, environment);
        child.Wait();
        return child.ExitCode;
    }

    TestProject Inspect(string compiler, string path, string profile) {
        List<string> args;
        args.Add("project"); args.Add("info"); args.Add(path);
        if (profile != "") { args.Add("--profile"); args.Add(profile); }
        Process probe = Process.Start(compiler, args.ToArray(), "", true);
        ProcessOutput info = probe.Capture(int.MaxValue);
        if (info.ExitCode != 0) throw IOException(info.StandardError);
        return Json.Deserialize<TestProject>(info.StandardOutput);
    }

    string[] Discover(string compiler, string tests, string scratch, string profile) {
        List<string> files;
        HashSet<string> seen;
        if (Directory.Exists(tests)) {
            // Ask the project resolver for sources so nested projects, generated
            // directories and symbolic links follow the same rules as a build.
            File.WriteAllText(Path.Combine(scratch, "bolt.proj"), "format = 1\n[project]\nname = \"Discovery\"\nkind = \"static-library\"\n[sources]\nroots = [" + Quote(tests) + "]\n");
            TestProject discovery = Inspect(compiler, scratch, profile);
            for (string file : discovery.sources) {
                if (!file.EndsWith(".test.bolt")) continue;
                string leaf = Path.GetFileName(file);
                string name = leaf.Substring(0, leaf.Length - ".test.bolt".Length);
                if (!Identifier(name) || !seen.Add(name)) {
                    throw ArgumentException("Expected a unique Bolt identifier before .test.bolt: " + file);
                }
                files.Add(file);
            }
        }
        return files.ToArray();
    }

    void WriteProject(TestProject& project, string scratch, string tests, string profile) {
        string src = Path.Combine(scratch, "src");
        Directory.Create(src);
        List<string> roots;
        roots.Add(src);
        string deps = "";
        string native = "";
        bool rootIsSource = false;
        for (string root : project.source_roots)
            if (root == project.root) rootIsSource = true;
        if (rootIsSource) {
            // A manifest is a project boundary. A temporary project cannot
            // enumerate another manifest's own directory as a source root.
            string mirror = Path.Combine(scratch, "subject");
            Directory.Create(mirror);
            roots.Add(mi)BOLT_LIB"
R"BOLT_LIB(rror);
            for (string file : project.sources) {
                if (!file.StartsWith(project.root + "/")) continue;
                string copy = Path.Combine(mirror, file.Substring(project.root.Length + 1));
                Directory.Create(Path.GetDirectoryName(copy));
                File.Copy(file, copy);
            }
        } else roots.Add(tests);
        // When the main project already owns test sources, adding it as a
        // separately linked library would claim those files twice.
        bool ownsTests = false;
        for (string file : project.sources)
            if (file.StartsWith(tests + "/")) ownsTests = true;
        if (project.kind == "executable" || ownsTests) {
            for (string root : project.source_roots) {
                if (rootIsSource && (root == project.root || root.StartsWith(project.root + "/"))) continue;
                roots.Add(root);
            }
            int index = 0;
            for (TestDependency dep : project.dependencies) {
                deps += Path.GetFileName(scratch) + "Dep" + index + " = { path = " + Quote(dep.project_file) + " }\n";
                index++;
            }
            string[] libraries = project.native.libraries;
            for (int i = 0; i < libraries.Length; i++) {
                if (Path.GetDirectoryName(libraries[i]) != "")
                    libraries[i] = Path.Combine(project.root, libraries[i]);
            }
            native = "[native]\ninclude_dirs = " + Strings(project.native.include_dirs) +
                "\nlibrary_dirs = " + Strings(project.native.library_dirs) +
                "\nruntime_dirs = " + Strings(project.native.runtime_dirs) +
                "\nlibraries = " + Strings(libraries) + "\n";
        } else {
            deps = Path.GetFileName(scratch) + "Subject = { path = " + Quote(project.project_file) + " }\n";
        }

        string manifest = "format = 1\n[project]\nname = " + Quote(Path.GetFileName(scratch)) +
            "\nentry = \"BoltTests.Generated.Entry\"\n[sources]\nroots = " + Strings(roots.ToArray()) +
            "\n[dependencies]\n" + deps + native;
        File.WriteAllText(Path.Combine(scratch, "bolt.proj"), manifest);
        TestProfile settings = profile == "Debug" ? project.profiles.Debug : project.profiles.Release;
        File.WriteAllText(Path.Combine(scratch, "bolt.conf"), "format = 1\n[language]\nprelude = " +
            (project.language.prelude ? "true" : "false") + "\ndefines = " + Strings(project.language.defines) +
            "\n[profiles." + profile + "]\noptimization = " + Quote(settings.optimization) +
            "\ndebug_info = " + (settings.debug_info ? "true" : "false") + "\n");
    }

    void WriteEntry(string scratch, const string[]& files) {
        string entry = "import System\nnamespace BoltTests.Generated;\npublic static class Entry { public: int Main(string[] args) {\n";
        for (int i = 0; i < files.Length; i++) {
            string leaf = Path.GetFileName(files[i]);
            string name = leaf.Substring(0, leaf.Length - ".test.bolt".Length);
            entry += "if (args[0] == \"" + i + "\") { Action test = BoltTests." + name + ".Run; test(); return 0; }\n";
        }
        File.WriteAllText(Path.Combine(scratch, "src/Entry.bolt"), entry + "return 1; } }\n");
    }

    int Test(string compiler, TestProject& project, string scratch) {
        string tests = Path.Combine(project.root, "tests");
        string[] files = Discover(compiler, tests, scratch, project.profile);
        if (files.Length == 0) {
            Trace.WriteLine("No *.test.bolt files found under " + tests);
            return 1;
        }
        WriteProject(project, scratch, tests, project.profile);
        WriteEntry(scratch, files);
        string[] buildEnv = ["BOLT_BUILD_ROOT=" + Path.Combine(scratch, "build")];
        if (Execute(compiler, ["compile", scratch, "--project-dependency-root", project.root,
            "--profile", project.profile, "--require-native", "--no-timings"], project.root, buildEnv) != 0)
            return 1;
        int failures = 0;
  )BOLT_LIB"
R"BOLT_LIB(      for (int i = 0; i < files.Length; i++) {
            string label = files[i].Substring(tests.Length + 1);
            // Use the ordinary launcher so native runtime directories from
            // both the project and its dependencies are on the search path.
            int status = Execute(compiler, ["run", scratch, "--project-dependency-root", project.root, "--no-compile", "--require-native",
                "--profile", project.profile, "--working-directory", project.root, "--", (string)i], project.root, buildEnv);
            if (status == 0) Print("PASS " + label);
            else {
                Print("FAIL " + label + " (exit " + status + ")");
                failures++;
            }
        }
        Print($"{files.Length - failures} passed, {failures} failed");
        return failures == 0 ? 0 : 1;
    }

    void Clean(string scratch) {
#ifdef Windows
        // A just-exited test's mapped executable or DLL can remain busy briefly.
        for (int attempt = 0; attempt < 5; attempt++) {
            try { Directory.Delete(scratch); return; }
            catch (Exception& error) { Thread.Sleep(20 << attempt); }
        }
#endif
        Directory.Delete(scratch);
    }

public:
    int Main(string[] args) {
        string compiler = args[0], path = ".", profile = "";
        bool havePath = false;
        for (int i = 1; i < args.Length; i++) {
            if ((args[i] == "--debug" || args[i] == "--release") && profile == "") {
                profile = args[i] == "--debug" ? "Debug" : "Release";
            } elif (!args[i].StartsWith("-") && !havePath) {
                path = args[i]; havePath = true;
            } else {
                Trace.WriteLine("Usage: bolt test [project] [--debug|--release]");
                return 1;
            }
        }
        TestProject project = Inspect(compiler, path, profile);
        string scratch = Path.Combine(Environment.TemporaryDirectory,
            "BoltTest" + RandomNumberGenerator.GetUInt64());
        if (Directory.Exists(scratch)) throw IOException("Test build directory already exists.");
        Directory.Create(scratch);
        try { return Test(compiler, project, scratch); }
        finally { Clean(scratch); }
    }
}
)BOLT_LIB"
