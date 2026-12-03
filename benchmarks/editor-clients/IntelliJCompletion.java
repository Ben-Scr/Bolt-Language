import dev.bolt.idea.core.BoltSession;
import java.nio.file.*;
import java.util.*;

/** Compile alongside the IntelliJ plugin's core classes, then pass the path to bolt. */
public class IntelliJCompletion {
    public static void main(String[] args) throws Exception {
        Path bolt = Path.of(args[0]).toRealPath();
        Path root = Files.createTempDirectory("bolt-idea-completion-");
        Path file = root.resolve("Program.bolt"), project = root.resolve("bolt.project");
        Path library = root.resolve("Library.bolt");
        String header = "public class Widget { public: int Value; }\nstatic class Program { public:\n";
        var source = new StringBuilder(header);
        for (int i = 0; i < 120; i++) source.append("int Method").append(i).append("(int n) { return n + 3; }\n");
        source.append("void Main() { Widget widget; widget");
        int caret = source.length();
        String original = source.append("; } }").toString();
        String edited = original.substring(0, caret) + "." + original.substring(caret);
        double[] times = new double[30];
        try (BoltSession session = new BoltSession()) {
            Files.writeString(project, "{}");
            Files.writeString(file, original);
            var dependencies = new StringBuilder();
            for (int type = 0; type < 16; type++) {
                dependencies.append("public class Library").append(type).append(" { public:\n");
                for (int method = 0; method < 24; method++)
                    dependencies.append("int Compute").append(method).append("(int n) { return n + 3; }\n");
                dependencies.append("}\n");
            }
            Files.writeString(library, dependencies);
            for (int i = -5; i < times.length; i++) {
                session.query(bolt, root, Map.of(file, original), file, 0, "textDocument/hover",
                    header.indexOf("Widget"), Map.of(), () -> {});
                long start = System.nanoTime();
                var items = session.complete(bolt, root, Map.of(file, edited), file, 0, caret + 1, () -> {});
                double elapsed = (System.nanoTime() - start) / 1e6;
                if (items.stream().noneMatch(item -> item.name().equals("Value")))
                    throw new AssertionError("Missing widget.Value recommendation");
                if (i >= 0) times[i] = elapsed;
            }
        } finally {
            Files.deleteIfExists(file);
            Files.deleteIfExists(library);
            Files.deleteIfExists(project);
            Files.deleteIfExists(root);
        }
        double[] sorted = times.clone();
        Arrays.sort(sorted);
        System.out.printf(Locale.ROOT, "{\"name\":\"IntelliJ member completion\",\"utf16\":%d,\"samples\":%d,\"medianMs\":%.6f,\"p95Ms\":%.6f,\"rawMs\":%s}%n",
            edited.length(), times.length, (sorted[14] + sorted[15]) / 2, sorted[28], Arrays.toString(times));
    }
}
