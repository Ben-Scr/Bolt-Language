package dev.bolt.idea;

import com.intellij.openapi.editor.Document;
import com.intellij.openapi.editor.colors.TextAttributesKey;
import com.intellij.openapi.editor.impl.DocumentMarkupModel;
import com.intellij.openapi.editor.markup.HighlighterLayer;
import com.intellij.openapi.editor.markup.HighlighterTargetArea;
import com.intellij.openapi.editor.markup.RangeHighlighter;
import com.intellij.openapi.project.Project;
import com.intellij.openapi.vfs.VirtualFile;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Project-specific document markup is shared by split editors and tracks edits between analyses. */
final class BoltSemanticHighlights {
    record ColorSpan(int start, int end, TextAttributesKey key) {}
    private final Map<VirtualFile, List<RangeHighlighter>> byFile = new HashMap<>();

    // All markup access is on the EDT. Match using the current, editor-tracked offsets.
    void replace(Project project, VirtualFile file, Document doc, List<ColorSpan> colors) {
        if (colors.isEmpty()) {
            clear(file);
            return;
        }
        var previous = new HashMap<ColorSpan, RangeHighlighter>();
        for (var marker : byFile.getOrDefault(file, List.of())) {
            if (marker.isValid()) {
                var old = previous.put(new ColorSpan(marker.getStartOffset(), marker.getEndOffset(),
                    marker.getTextAttributesKey()), marker);
                if (old != null) old.dispose();
            }
        }
        var model = DocumentMarkupModel.forDocument(doc, project, true);
        var current = new ArrayList<RangeHighlighter>(colors.size());
        for (var color : colors) {
            var marker = previous.remove(color);
            if (marker == null) marker = model.addRangeHighlighter(color.key(), color.start(), color.end(),
                HighlighterLayer.ADDITIONAL_SYNTAX, HighlighterTargetArea.EXACT_RANGE);
            current.add(marker);
        }
        previous.values().forEach(RangeHighlighter::dispose);
        byFile.put(file, current);
    }

    void clear(VirtualFile file) {
        var markers = byFile.remove(file);
        if (markers != null) markers.forEach(RangeHighlighter::dispose);
    }

    void clear() {
        for (var markers : byFile.values()) markers.forEach(RangeHighlighter::dispose);
        byFile.clear();
    }
}
