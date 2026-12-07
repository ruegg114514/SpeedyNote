#include "MarkdownMath.h"

#include "MathRenderer.h"
#include "MathTextObject.h"

#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>

namespace MarkdownMath {
namespace {

// Private-use characters make the placeholder impossible to collide with
// real note text while still being plain text for Qt's Markdown parser.
const QChar kTokenOpen(0xE000);
const QChar kTokenClose(0xE001);

QString makeToken(int index) {
    return QString(kTokenOpen) + QString::number(index) + QString(kTokenClose);
}

/// Find the closing token of a $...$ / $$...$$ span.
/// Returns the index of the first closing '$' (block: first of the two '$$'),
/// or -1 when the span is unterminated.
int findDollarEnd(const QString& source, int from, bool block) {
    const int n = source.size();
    for (int j = from; j < n; ++j) {
        const QChar c = source.at(j);
        if (c == QLatin1Char('\\')) {
            ++j;  // skip the escaped character
            continue;
        }
        if (!block && c == QLatin1Char('\n')) {
            return -1;  // inline math never spans a line break
        }
        if (c == QLatin1Char('$')) {
            if (!block) return j;
            if (j + 1 < n && source.at(j + 1) == QLatin1Char('$')) return j;
        }
    }
    return -1;
}

/// Find the closing "\\)" or "\\]" of a LaTeX-delimited span.
/// Returns the index of the backslash that starts the closer, or -1.
int findLatexEnd(const QString& source, int from, bool display) {
    const int n = source.size();
    const QChar closer = display ? QLatin1Char(']') : QLatin1Char(')');
    for (int j = from; j < n; ++j) {
        const QChar c = source.at(j);
        if (c == QLatin1Char('\\')) {
            if (j + 1 < n && source.at(j + 1) == closer) return j;
            ++j;  // skip the escaped character (e.g. "\\(" inside the body)
            continue;
        }
        if (!display && c == QLatin1Char('\n')) {
            return -1;  // inline math never spans a line break
        }
    }
    return -1;
}

QTextCursor findToken(QTextDocument* document, const QString& token) {
    QTextCursor cursor(document);
    cursor.movePosition(QTextCursor::Start);
    return document->find(token, cursor);
}

/// A math span is only accepted when it actually carries a formula. This also
/// keeps currency-style "$ 5" and stray brackets out of the math path.
bool acceptableBody(const QString& body, bool block) {
    if (body.trimmed().isEmpty()) return false;
    if (block) return true;
    return !body.at(0).isSpace()
        && !body.at(body.length() - 1).isSpace()
        && !body.contains(QLatin1Char('\n'));
}

/// Rewrite a display formula so its fractions are typeset at display size.
///
/// JKQTMathText has no notion of display vs text style: it treats \frac as
/// \tfrac and shrinks the numerator and denominator to 0.7x. LaTeX — and the
/// KaTeX/MathJax rendering this is compared against — keeps them at full size
/// inside $$...$$, which is why fractions in display formulas looked smaller
/// than the surrounding text. \dfrac is the exact instruction for that, the
/// parser knows it, and draw() does not downgrade it.
///
/// Inline math is left alone: a small fraction is correct there.
QString displayLatex(const QString& latex) {
    QString out = latex;
    out.replace(QLatin1String("\\frac"), QLatin1String("\\dfrac"));
    return out;
}

/// Drop the optional row-gap argument of a row break: "\\[10pt]".
///
/// LaTeX accepts `\\[10pt]` to add space between rows. JKQTMathText's matrix
/// parser does not read that argument, so the "[10pt]" was rendered as literal
/// text inside the matrix and pushed everything after it out of place — the
/// garbled, overlapping cases/arrays in the screenshots.
QString stripRowGapArgs(const QString& latex) {
    QString out;
    out.reserve(latex.size());

    int i = 0;
    while (i < latex.size()) {
        if (latex.at(i) == QLatin1Char('\\')
            && i + 1 < latex.size()
            && latex.at(i + 1) == QLatin1Char('\\')) {
            out += QLatin1String("\\\\");
            i += 2;

            // A gap specification may follow: optional spaces, then "[...]".
            int j = i;
            while (j < latex.size() && latex.at(j).isSpace()) ++j;
            if (j < latex.size() && latex.at(j) == QLatin1Char('[')) {
                const int close = latex.indexOf(QLatin1Char(']'), j);
                if (close > j) {
                    i = close + 1;
                    continue;
                }
            }
            continue;
        }
        out += latex.at(i);
        ++i;
    }
    return out;
}

}  // namespace

QString placeholderize(const QString& markdown, QVector<Segment>* segments) {
    if (segments) segments->clear();

    const int n = markdown.size();
    QString out;
    out.reserve(n + 32);

    int i = 0;
    while (i < n) {
        const QChar ch = markdown.at(i);

        // ---- fenced code block: copy verbatim, never look inside ----------
        if (ch == QLatin1Char('`')) {
            int fence = 0;
            while (i + fence < n && markdown.at(i + fence) == QLatin1Char('`')) ++fence;
            if (fence >= 3) {
                const QString closeFence(fence, QLatin1Char('`'));
                const int close = markdown.indexOf(closeFence, i + fence);
                const int end = close < 0 ? n : close + fence;
                out += markdown.mid(i, end - i);
                i = end;
                continue;
            }
            // ---- inline code span ----
            const int close = markdown.indexOf(QLatin1Char('`'), i + 1);
            const int end = close < 0 ? n : close + 1;
            out += markdown.mid(i, end - i);
            i = end;
            continue;
        }

        // ---- backslash: escapes and LaTeX-style math delimiters ----------
        if (ch == QLatin1Char('\\') && i + 1 < n) {
            const QChar next = markdown.at(i + 1);

            // "\$" is a literal dollar sign, not a delimiter.
            if (next == QLatin1Char('$')) {
                out += markdown.mid(i, 2);
                i += 2;
                continue;
            }
            // "\\" is an escaped backslash; copy both so the second one is
            // never mistaken for the start of "\(" / "\[".
            if (next == QLatin1Char('\\')) {
                out += markdown.mid(i, 2);
                i += 2;
                continue;
            }
            // \(...\) / \[...\]: LaTeX's own delimiters. Qt's Markdown parser
            // would turn "\(" into a plain "(" and print the formula source,
            // so these must be captured before the document sees them.
            if (next == QLatin1Char('(') || next == QLatin1Char('[')) {
                const bool display = next == QLatin1Char('[');
                const int bodyStart = i + 2;
                const int close = findLatexEnd(markdown, bodyStart, display);
                if (close >= 0) {
                    const QString body = markdown.mid(bodyStart, close - bodyStart);
                    if (acceptableBody(body, display)) {
                        Segment segment;
                        segment.latex = body;
                        segment.token = makeToken(segments ? segments->size() : 0);
                        segment.block = display;
                        segment.open = display ? QStringLiteral("\\[")
                                               : QStringLiteral("\\(");
                        segment.close = display ? QStringLiteral("\\]")
                                                : QStringLiteral("\\)");
                        if (segments) segments->append(segment);
                        out += segment.token;
                        i = close + 2;
                        continue;
                    }
                }
            }
            out += ch;
            ++i;
            continue;
        }

        // ---- $...$ / $$...$$ ---------------------------------------------
        if (ch == QLatin1Char('$')) {
            const bool block = (i + 1 < n && markdown.at(i + 1) == QLatin1Char('$'));
            const int bodyStart = i + (block ? 2 : 1);
            const int close = findDollarEnd(markdown, bodyStart, block);
            if (close >= 0) {
                const QString body = markdown.mid(bodyStart, close - bodyStart);
                if (acceptableBody(body, block)) {
                    Segment segment;
                    segment.latex = body;
                    segment.token = makeToken(segments ? segments->size() : 0);
                    segment.block = block;
                    segment.open = block ? QStringLiteral("$$") : QStringLiteral("$");
                    segment.close = block ? QStringLiteral("$$") : QStringLiteral("$");
                    if (segments) segments->append(segment);
                    out += segment.token;
                    i = block ? close + 2 : close + 1;
                    continue;
                }
            }
            out += ch;
            ++i;
            continue;
        }

        out += ch;
        ++i;
    }

    return out;
}

qreal injectImages(QTextDocument* document, const QVector<Segment>& segments,
                  const Options& options) {
    if (!document || segments.isEmpty()) return 0.0;

    // The handler must be registered before the document lays the first
    // object out, otherwise QTextDocument draws nothing for it.
    MathTextObject::registerOn(document);

    // Width the objects may use. A formula that would have to shrink below
    // MathTextObject::minimumScale() keeps its natural size instead, and the
    // caller has to widen the document for it.
    qreal usableWidth = 0.0;
    if (document->textWidth() > 0.0)
        usableWidth = document->textWidth() - 2.0 * document->documentMargin() - 2.0;

    qreal requiredWidth = 0.0;
    for (const Segment& segment : segments) {
        // Display formulas get \dfrac so their fractions keep the body size
        // (see displayLatex()), and every formula loses the "\\[10pt]" row-gap
        // argument the parser cannot read (see stripRowGapArgs()).
        const QString latex = stripRowGapArgs(
            segment.block ? displayLatex(segment.latex) : segment.latex);

        const MathGeometry geometry = MathRenderer::measure(
            latex, options.fontPx, options.color, options.dpr);

        if (!geometry.ok) {
            // Restore the original source (with its own delimiters) rather
            // than swallowing the formula.
            QTextCursor cursor = findToken(document, segment.token);
            if (!cursor.isNull()) {
                cursor.insertText(segment.open + segment.latex + segment.close);
            }
            continue;
        }

        if (options.allowOverflow && usableWidth > 0.0) {
            // The formula overflows once its fitted width would drop below the
            // legibility floor; ask the caller for room instead of shrinking.
            // The reply is a document width, so add back the margins the
            // handler subtracts (plus a small slack) to actually gain space.
            if (geometry.width * MathTextObject::minimumScale() > usableWidth) {
                const qreal documentWidth =
                    geometry.width + 2.0 * document->documentMargin() + 6.0;
                requiredWidth = qMax(requiredWidth, documentWidth);
            }
        }

        QTextCursor cursor = findToken(document, segment.token);
        if (cursor.isNull()) continue;

        cursor.removeSelectedText();

        // A document object, not an image: the handler resolves the final
        // width from the text width at layout time, so a formula wider than
        // the column is fitted to it instead of being clipped (see
        // MathTextObject.h for the full reasoning).
        QTextCharFormat format = MathTextObject::formatFor(
            latex, options.fontPx, options.color, options.dpr,
            options.allowOverflow);
        // QTextCharFormat pins an inline object to the baseline, which would
        // sit a formula with a real descent too high. Centring it in the line
        // is the best Qt offers without a custom line breaker.
        format.setVerticalAlignment(QTextCharFormat::AlignMiddle);
        cursor.insertText(QString(QChar(QChar::ObjectReplacementCharacter)), format);

        if (segment.block) {
            QTextBlockFormat blockFormat = cursor.blockFormat();
            blockFormat.setAlignment(Qt::AlignHCenter);
            blockFormat.setTopMargin(2);
            blockFormat.setBottomMargin(2);
            cursor.setBlockFormat(blockFormat);
        }
    }
    return requiredWidth;
}

qreal renderIntoDocument(QTextDocument* document, const QString& markdown,
                        const Options& options, qreal textWidth) {
    if (!document) return 0.0;
    QVector<Segment> segments;
    const QString source = placeholderize(markdown, &segments);
    document->setMarkdown(source);

    // Apply the width before injecting: the object handler measures against
    // textWidth. When it is still unknown (the widget has no size yet),
    // QTextEdit sets it on its next resize and the document re-lays the
    // objects out, so nothing is lost.
    if (textWidth > 0.0) document->setTextWidth(textWidth);

    return injectImages(document, segments, options);
}

}  // namespace MarkdownMath
