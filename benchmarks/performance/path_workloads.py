"""Generate reproducible UTF-8 inputs and independently normalized POSIX path expectations."""
import json
import posixpath
import random


def path_sets():
    rng = random.Random(510237)
    names = ["project", "media", "docs", "äpfel", "家", "😀", "..hidden", "...", ".env", "über-中", "x" * 92]
    sets = {}
    for shape in ("varied", "canonical", "collapse"):
        paths = []
        for i in range(32):
            if shape == "canonical":
                parts = [rng.choice(names) for _ in range(4 + i % 42)]
                path = "/" + "/".join(parts) + ("/" if i % 4 == 0 else "")
            elif shape == "collapse":
                parts = ["root"] + [rng.choice(names) + str(k) for k in range(8 + i % 31)]
                path = "/" + "/".join(parts + [".."] * (len(parts) - i % 5) + ["é"])
                path += "/." if i % 2 else ""
            else:
                count = 18 + i % 47
                path = "/"
                for k in range(count):
                    choice = rng.randrange(12)
                    path += ".." if choice < 3 else "." if choice == 3 else rng.choice(names)
                    if k + 1 < count:
                        path += "/" * rng.choice([1, 1, 1, 1, 2, 4])
                path += rng.choice(["", "/", "//", "/.", "/.."])
            paths.append(path)
        sets[shape] = paths
    return sets


def normalized(path):
    result = "/" + posixpath.normpath(path).lstrip("/")
    if result != "/" and (path.endswith("/") or path.rsplit("/", 1)[-1] in (".", "..")):
        result += "/"
    return result


def path_workload(case, fixture):
    paths = path_sets()[case.rsplit("-", 1)[-1]]
    expected = [normalized(path) for path in paths]
    if fixture.suffix == ".c":
        core = fixture.read_text(encoding="utf-8").split("int main(void) {", 1)[0]
        program = core + """int main(void) {
    static const char *inputs[] = {@INPUTS@};
    static const char *outputs[] = {@OUTPUTS@};
    uint64_t sum = 0;
    for (int i = 0; i < 131072; i++) {
        int k = (i ^ (i >> 3)) & 31;
        char *path = normalize_absolute(inputs[k]);
        if (!path || strcmp(path, outputs[k]) != 0) { free(path); return 1; }
        sum += strlen(path);
        free(path);
    }
    printf("%" PRIu64 "\\n", sum);
    return 0;
}
"""
    else:
        program = """import System.IO
static class Program {
public:
    int Main() {
        string[] inputs = { @INPUTS@ };
        string[] outputs = { @OUTPUTS@ };
        ulong sum = 0ul;
        for (int i = 0; i < 131072; i++) {
            int k = (i ^ (i >> 3)) & 31;
            string path = Path.GetFullPath(inputs[k]);
            if (path != outputs[k]) return 1;
            sum += (ulong)path.ByteLength;
        }
        Print(sum);
        return 0;
    }
}
"""
    def literals(strings):
        return ",\n".join(json.dumps(string, ensure_ascii=False) for string in strings)
    return program.replace("@INPUTS@", literals(paths)).replace("@OUTPUTS@", literals(expected)).encode("utf-8")
