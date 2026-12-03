using System.Diagnostics;
using System.Reflection;
using System.Text;
using System.Text.Json;
using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.Classification;
using Microsoft.CodeAnalysis.Completion;
using Microsoft.CodeAnalysis.CSharp;
using Microsoft.CodeAnalysis.FindSymbols;
using Microsoft.CodeAnalysis.Host.Mef;
using Microsoft.CodeAnalysis.QuickInfo;
using Microsoft.CodeAnalysis.Text;

if (args.Length > 4)
    throw new ArgumentException("Usage: Roslyn [methods=128] [samples=30] [warmups=5] [output.json]");
int methods = args.Length > 0 ? int.Parse(args[0]) : 128;
int samples = args.Length > 1 ? int.Parse(args[1]) : 30;
int warmups = args.Length > 2 ? int.Parse(args[2]) : 5;
if (methods < 1 || samples < 1 || warmups < 0)
    throw new ArgumentOutOfRangeException(nameof(args));

var source = new StringBuilder("public class Widget { public int Value; public int Add(int x) { return Value + x; } }\npublic class Bench {\n");
for (int i = 0; i < methods; i++)
    source.Append($"    int Compute{i}(Widget widget, int input) {{ return widget.Add(input) + {i}; }}\n");
source.Append("}\nstatic class Program { public static void Main() {} }\n");
var code = source.ToString();
var text = SourceText.From(code, Encoding.UTF8);
int member = code.LastIndexOf("widget.Add", StringComparison.Ordinal) + "widget.".Length;
int argument = member + "Add(".Length;
int definitionOffset = code.IndexOf("Add(", StringComparison.Ordinal);
var editSpan = new TextSpan(code.IndexOf(" + 0;", StringComparison.Ordinal) + 3, 1);
var fullSpan = new TextSpan(0, text.Length);

var host = MefHostServices.Create(MefHostServices.DefaultAssemblies);
using var workspace = new AdhocWorkspace(host);
var project = workspace.AddProject("Bench", LanguageNames.CSharp)
    .WithCompilationOptions(new CSharpCompilationOptions(OutputKind.ConsoleApplication))
    .AddMetadataReference(MetadataReference.CreateFromFile(typeof(object).Assembly.Location));
if (!workspace.TryApplyChanges(project.Solution))
    throw new InvalidOperationException("Could not configure the project.");
long openStart = Stopwatch.GetTimestamp();
var document = workspace.AddDocument(project.Id, "Bench.cs", text);
workspace.OpenDocument(document.Id);
document = workspace.CurrentSolution.GetDocument(document.Id)!;
var firstColors = await Classify();
double openToFirstClassificationMs = Stopwatch.GetElapsedTime(openStart).TotalMilliseconds;
VerifyColors(firstColors);
var completion = CompletionService.GetService(document) ?? throw new InvalidOperationException("Missing C# completion service");
var quickInfo = QuickInfoService.GetService(document) ?? throw new InvalidOperationException("Missing C# Quick Info service");
var results = new Dictionary<string, object>();

async Task Measure<T>(string name, Func<Task<T>> operation, Func<T, int> verify)
{
    var ms = new List<double>(samples);
    int count = 0;
    for (int i = 0; i < warmups + samples; i++)
    {
        long start = Stopwatch.GetTimestamp();
        var result = await operation();
        double elapsed = Stopwatch.GetElapsedTime(start).TotalMilliseconds;
        count = verify(result);
        if (i >= warmups) ms.Add(elapsed);
    }
    double[] sorted = ms.Order().ToArray();
    results.Add(name, new { median_ms = (sorted[(samples - 1) / 2] + sorted[samples / 2]) / 2,
        p95_ms = sorted[(int)Math.Ceiling(samples * .95) - 1], result_count = count, samples_ms = ms });
}

async Task<ClassifiedSpan[]> Classify() =>
    (await Classifier.GetClassifiedSpansAsync(document, fullSpan, CancellationToken.None)).ToArray();

int VerifyColors(ClassifiedSpan[] spans)
{
    if (!spans.Any(s => s.ClassificationType == ClassificationTypeNames.MethodName && s.TextSpan.Start == member))
        throw new InvalidOperationException("Call did not receive semantic method coloring.");
    return spans.Length;
}

void Edit()
{
    text = text.WithChanges(new TextChange(editSpan, text[editSpan.Start] == '0' ? "1" : "0"));
    var edited = document.WithText(text);
    if (!workspace.TryApplyChanges(edited.Project.Solution))
        throw new InvalidOperationException("Could not apply edit.");
    document = workspace.CurrentSolution.GetDocument(document.Id)!;
}

int VerifyCompletion(CompletionList? list)
{
    if (list == null || !list.ItemsList.Any(i => i.DisplayText == "Add") || !list.ItemsList.Any(i => i.DisplayText == "Value"))
        throw new InvalidOperationException("Member completion did not resolve Widget.");
    return list.ItemsList.Count;
}

await Measure("member_completion", () => completion.GetCompletionsAsync(document, member), VerifyCompletion);
await Measure("scope_completion", () => completion.GetCompletionsAsync(document, argument), list =>
{
    if (list == null || !list.ItemsList.Any(i => i.DisplayText == "input"))
        throw new InvalidOperationException("Missing local parameter.");
    return list.ItemsList.Count;
});
await Measure("hover", () => quickInfo.GetQuickInfoAsync(document, member + 1), info =>
{
    if (info == null || !info.Sections.SelectMany(s => s.TaggedParts).Any(p => p.Text == "Add"))
        throw new InvalidOperationException("Quick Info did not return Add.");
    return info.Sections.Length;
});
await Measure("definition", async () =>
{
    var symbol = await SymbolFinder.FindSymbolAtPositionAsync(document, member + 1);
    return symbol == null ? null : await SymbolFinder.FindSourceDefinitionAsync(symbol, document.Project.Solution);
}, symbol =>
{
    if (symbol?.Name != "Add" || !symbol.Locations.Any(l => l.IsInSource && l.SourceSpan.Start == definitionOffset))
        throw new InvalidOperationException("Wrong source definition.");
    return symbol.Locations.Length;
});
await Measure("references", async () =>
{
    var symbol = await SymbolFinder.FindSymbolAtPositionAsync(document, member + 1);
    if (symbol == null) throw new InvalidOperationException("No symbol at call.");
    return (await SymbolFinder.FindReferencesAsync(symbol, document.Project.Solution))
        .Sum(s => s.Locations.Count() + s.Definition.Locations.Count(l => l.IsInSource));
}, count => count == methods + 1 ? count : throw new InvalidOperationException("Reference count mismatch."));
await Measure("semantic_tokens", Classify, VerifyColors);
await Measure("edit_to_semantic_tokens", async () => { Edit(); return await Classify(); }, VerifyColors);
await Measure("edit_to_member_completion", async () => { Edit(); return await completion.GetCompletionsAsync(document, member); }, VerifyCompletion);
await Measure("edit_to_diagnostics", async () =>
{
    Edit();
    var model = await document.GetSemanticModelAsync() ?? throw new InvalidOperationException("No semantic model.");
    return model.GetDiagnostics();
}, diagnostics => diagnostics.Any(d => d.Severity == DiagnosticSeverity.Error)
    ? throw new InvalidOperationException("Unexpected compiler errors.") : diagnostics.Length);

var report = new { engine = "Roslyn in-process workspace APIs", runtime = Environment.Version.ToString(),
    roslyn = typeof(Classifier).Assembly.GetCustomAttribute<AssemblyInformationalVersionAttribute>()?.InformationalVersion,
    methods, samples, warmups, bytes = Encoding.UTF8.GetByteCount(code),
    open_to_first_classification_ms = openToFirstClassificationMs, results };
string json = JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true });
if (args.Length == 4) File.WriteAllText(args[3], json + "\n");
else Console.WriteLine(json);
