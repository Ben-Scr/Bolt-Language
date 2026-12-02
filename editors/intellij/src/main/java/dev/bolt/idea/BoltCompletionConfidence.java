package dev.bolt.idea;

import com.intellij.codeInsight.completion.CompletionConfidence;
import com.intellij.psi.PsiElement;
import com.intellij.psi.PsiFile;
import com.intellij.util.ThreeState;
import dev.bolt.idea.core.BoltCompletion;

/** Allow interpolation expressions even though their parent PSI token is a string. */
public final class BoltCompletionConfidence extends CompletionConfidence {
    @Override public ThreeState shouldSkipAutopopup(PsiElement context, PsiFile file, int offset) {
        if (!(file instanceof BoltPsiFile)) return ThreeState.UNSURE;
        return isCode(file, offset) ? ThreeState.NO : ThreeState.YES;
    }
    static boolean isCode(PsiFile file, int offset) {
        if (offset == 0) return true;
        if (offset < 0 || offset > file.getTextLength()) return false;
        // The scanner assigns the caret at a token boundary to the token on its left.
        var leaf = file.findElementAt(offset - 1);
        if (leaf == null)
            return BoltCompletion.isCode(file.getText(), offset);
        var type = leaf.getNode().getElementType();
        if (BoltTokenTypes.COMMENTS.contains(type)) return false;
        if (!BoltTokenTypes.STRINGS.contains(type)) return true;
        return BoltCompletion.isCode(leaf.getNode().getChars(), offset - leaf.getTextRange().getStartOffset());
    }
}
