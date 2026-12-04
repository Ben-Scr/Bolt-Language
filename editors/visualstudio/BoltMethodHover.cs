using Microsoft.VisualStudio.Language.Intellisense;
using Microsoft.VisualStudio.PlatformUI;
using Microsoft.VisualStudio.Imaging;
using Microsoft.VisualStudio.Imaging.Interop;
using Microsoft.VisualStudio.Shell;
using Microsoft.VisualStudio.Text;
using Microsoft.VisualStudio.Text.Classification;
using Microsoft.VisualStudio.Utilities;
using System;
using System.ComponentModel.Composition;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Documents;
using System.Windows.Media;

namespace Bolt.VisualStudio
{
    [Export(typeof(IAsyncQuickInfoSourceProvider)), Name("Bolt method signatures"), ContentType("Bolt")]
    internal sealed class MethodHoverProvider : IAsyncQuickInfoSourceProvider
    {
        [Import] internal ITextDocumentFactoryService Documents = null;
        [Import] internal IClassificationFormatMapService Formats = null;
        public IAsyncQuickInfoSource TryCreateQuickInfoSource(ITextBuffer buffer) =>
            Documents.TryGetTextDocument(buffer, out var document) ? new MethodHover(buffer, document, Formats) : null;
    }

    internal sealed class MethodHover : IAsyncQuickInfoSource
    {
        private readonly ITextBuffer buffer;
        private readonly ITextDocument document;
        private readonly IClassificationFormatMapService formats;
        private static readonly Lazy<ResourceDictionary> Navigation = new Lazy<ResourceDictionary>(() =>
            new ResourceDictionary { Source = new Uri("/Bolt.VisualStudio;component/HoverNavigation.xaml", UriKind.Relative) });
        internal MethodHover(ITextBuffer buffer, ITextDocument document, IClassificationFormatMapService formats)
        {
            this.buffer = buffer;
            this.document = document;
            this.formats = formats;
        }
        private sealed class Position { public int Line { get; set; } public int Character { get; set; } }
        private sealed class Range { public Position Start { get; set; } public Position End { get; set; } }
        private sealed class Token { public string Text { get; set; } public string Light { get; set; } public string Dark { get; set; } }
        private sealed class Page { public string Kind { get; set; } public string Layout { get; set; } public Token[] Runs { get; set; } public string Comment { get; set; } }
        private sealed class Response { public Page[] Pages { get; set; } public int Active { get; set; } public Range Range { get; set; } }
        private sealed class HoverCard : StackPanel, IInteractiveQuickInfoContent
        {
            public bool KeepQuickInfoOpen => IsKeyboardFocusWithin;
            public bool IsMouseOverAggregated => IsMouseOver;
        }

        public async Task<QuickInfoItem> GetQuickInfoItemAsync(IAsyncQuickInfoSession session, CancellationToken token)
        {
            var snapshot = buffer.CurrentSnapshot;
            var point = session.GetTriggerPoint(snapshot);
            var rpc = BoltClient.Active?.Rpc;
            if (!point.HasValue || rpc == null || !Uri.TryCreate(document.FilePath, UriKind.Absolute, out var uri)) return null;
            var line = point.Value.GetContainingLine();
            var response = await rpc.InvokeWithParameterObjectAsync<Response>("bolt/methodHover", new {
                textDocument = new { uri = uri.AbsoluteUri },
                position = new { line = line.LineNumber, character = point.Value.Position - line.Start.Position }
            }, token).ConfigureAwait(false);
            if (response?.Pages == null || response.Pages.Length == 0) return null;
            await ThreadHelper.JoinableTaskFactory.SwitchToMainThreadAsync(token);
            if (buffer.CurrentSnapshot != snapshot || session.TextView.IsClosed) return null;
            var range = response.Range;
            if (range == null || range.Start.Line != range.End.Line || range.Start.Line != line.LineNumber ||
                range.Start.Character < 0 || range.End.Character > line.Length || range.End.Character <= range.Start.Character) return null;
            var span = snapshot.CreateTrackingSpan(line.Start.Position + range.Start.Character,
                range.End.Character - range.Start.Character, SpanTrackingMode.EdgeExclusive);
            var font = formats.GetClassificationFormatMap(session.TextView).DefaultTextProperties;
            var card = new HoverCard();
            card.SetResourceReference(TextElement.ForegroundProperty, EnvironmentColors.ToolTipTextBrushKey);
            var header = new WrapPanel();
            var signature = new TextBlock { FontFamily = font.Typeface.FontFamily, FontSize = font.FontRenderingEmSize,
                TextWrapping = TextWrapping.Wrap, VerticalAlignment = VerticalAlignment.Center, MaxWidth = 640 };
            ImageMoniker? icon = response.Pages[0].Kind switch {
                "class" => KnownMonikers.ClassPublic, "struct" => KnownMonikers.StructurePublic,
                "interface" => KnownMonikers.InterfacePublic, "enum" => KnownMonikers.EnumerationPublic,
                "enumMember" => KnownMonikers.EnumerationItemPublic, "namespace" => KnownMonikers.Namespace,
                "concept" => KnownMonikers.InterfacePublic, "field" => KnownMonikers.FieldPublic,
                "property" => KnownMonikers.PropertyPublic, "event" => KnownMonikers.EventPublic,
                "parameter" or "typeParameter" => KnownMonikers.Parameter, "variable" => KnownMonikers.LocalVariable, _ => null
            };
            if (icon.HasValue) header.Children.Add(new CrispImage { Moniker = icon.Value, Width = 16, Height = 16,
                VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(0, 0, 5, 0) });
            header.Children.Add(signature);
            card.Children.Add(header);
            if (!string.IsNullOrEmpty(response.Pages[0].Layout)) card.Children.Add(new TextBlock {
                Text = response.Pages[0].Layout, Margin = new Thickness(icon.HasValue ? 21 : 0, 3, 0, 0),
                MaxWidth = 640, HorizontalAlignment = HorizontalAlignment.Left, TextWrapping = TextWrapping.Wrap });
            var comment = new TextBlock { TextWrapping = TextWrapping.Wrap, MaxWidth = 640, Margin = new Thickness(0, 4, 0, 0) };
            var count = new TextBlock { VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(6, 0, 0, 0) };
            int current = response.Active;
            void Show(int index)
            {
                current = (index + response.Pages.Length) % response.Pages.Length;
                var page = response.Pages[current];
                var dark = BoltEditor.DarkPalette();
                signature.Inlines.Clear();
                foreach (var part in page.Runs) {
                    var run = new Run(part.Text);
                    var color = dark ? part.Dark : part.Light;
                    if (!SystemParameters.HighContrast && color != null)
                        run.Foreground = new SolidColorBrush((Color)ColorConverter.ConvertFromString(color));
                    signature.Inlines.Add(run);
                }
                count.Text = (current + 1) + " / " + response.Pages.Length;
                comment.Text = page.Comment;
                comment.Visibility = string.IsNullOrEmpty(page.Comment) ? Visibility.Collapsed : Visibility.Visible;
            }
            Button Arrow(string path, string label, int delta)
            {
                var button = new Button { Content = Geometry.Parse(path), ToolTip = label,
                    Style = (Style)Navigation.Value["OverloadArrow"] };
                AutomationProperties.SetName(button, label);
                button.Click += (_, e) => { Show(current + delta); e.Handled = true; };
                return button;
            }
            if (response.Pages.Length > 1) {
                // Reserve the largest signature so wrapping or screen-edge placement cannot move the controls.
                double width = 0, height = 0;
                foreach (var page in response.Pages) {
                    signature.Text = string.Concat(page.Runs.Select(run => run.Text));
                    signature.Measure(new Size(signature.MaxWidth, double.PositiveInfinity));
                    width = Math.Max(width, signature.DesiredSize.Width);
                    height = Math.Max(height, signature.DesiredSize.Height);
                }
                signature.MinWidth = width;
                signature.MinHeight = height;
                var pager = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 3, 0, 0) };
                pager.Children.Add(Arrow("M 6,1 L 2,5 L 6,9", "Previous overload", -1));
                pager.Children.Add(Arrow("M 2,1 L 6,5 L 2,9", "Next overload", 1));
                pager.Children.Add(count);
                card.Children.Add(pager);
            }
            card.Children.Add(comment);
            Show(current);
            return new QuickInfoItem(span, card);
        }
        public void Dispose() { }
    }
}
