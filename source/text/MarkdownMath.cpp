#include "MarkdownMath.h"

#include "MathRenderer.h"

#include <QHash>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextImageFormat>
#include <QUrl>

namespace MarkdownMath {
namespace {

// Private-use characters make the placeholder impossible to collide with
// real note text while still being plain text for Qt's Markdown parser.
constexpr QChar kTokenOpen(0xE000);
constexpr QChar kTokenClose(0xE001);

QString makeToken(int index) {
    return QString(kTokenOpen) + QString::number(index) + QString(kTokenClose);
}

/// Find the closing token of a math span starting at @p from.
/// Returns the index of the first closing '$' (block: first of the two '$$'),
/// or -1 when the span is unterminated.
int findMathEnd(const QString& source, int from, bool block) {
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

QTextCursor findToken(QTextDocument* document, const QString& token) {
    QTextCursor cursor(document);
    cursor.movePosition(QTextCursor::Start);
    return document->find(token, cursor);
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

        // ---- "\$" is a literal dollar sign, not a delimiter --------------
        if (ch == QLatin1Char('\\') && i + 1 < n
            && markdown.at(i + 1) == QLatin1Char('$')) {
            out += markdown.mid(i, 2);
            i += 2;
            continue;
        }

        if (ch == QLatin1Char('$')) {
            const bool block = (i + 1 < n && markdown.at(i + 1) == QLatin1Char('$'));
            const int bodyStart = i + (block ? 2 : 1);
            const int close = findMathEnd(markdown, bodyStart, block);
            if (close >= 0) {
                const QString body = markdown.mid(bodyStart, close - bodyStart);
                bool valid = !body.trimmed().isEmpty();
                if (valid && !block) {
                    // A lone currency-style "$ 5" must not become math.
                    valid = !body.at(0).isSpace()
                            && !body.at(body.length() - 1).isSpace()
                            && !body.contains(QLatin1Char('\n'));
                }
                if (valid) {
                    const int index = segments ? segments->size() : 0;
                    const QString token = makeToken(index);
                    if (segments) {
                        Segment segment;
                        segment.latex = body;
                        segment.token = token;
                        segment.block = block;
                        segments->append(segment);
                    }
                    out += token;
                    i = block ? close + 2 : close + 1;
                    continue;
                }
            }
            // Unterminated / invalid: emit the dollar literally.
            out += ch;
            ++i;
            continue;
        }

        out += ch;
        ++i;
    }

    return out;
}

void injectImages(QTextDocument* document, const QVector<Segment>& segments,
                  const Options& options) {
    if (!document || segments.isEmpty()) return;

    for (const Segment& segment : segments) {
        const MathImage math = MathRenderer::render(
            segment.latex, options.fontPx, options.color, options.dpr);

        if (!math.ok) {
            // Restore the original source rather than swallowing it.
            QTextCursor cursor = findToken(document, segment.token);
            if (!cursor.isNull()) {
                cursor.insertText(segment.block
                    ? QStringLiteral("$$%1$$").arg(segment.latex)
                    : QStringLiteral("$%1$").arg(segment.latex));
            }
            continue;
        }

        const QString url = QStringLiteral("math://formula-%1")
                                .arg(QString::number(qHash(segment.token), 16));
        document->addResource(QTextDocument::ImageResource, QUrl(url), math.image);

        QTextCursor cursor = findToken(document, segment.token);
        if (cursor.isNull()) continue;

        cursor.removeSelectedText();

        QTextImageFormat format;
        format.setName(url);
        format.setWidth(math.widthPx);
        format.setHeight(math.heightPx);
        // NOTE: QTextImageFormat pins the image bottom to the baseline, so a
        // formula with a real descent would sit a little high. AlignMiddle is
        // the better compromise for notes that mix CJK text and math; a
        // QTextObjectInterface would be needed for pixel-exact baselines.
        format.setVerticalAlignment(QTextCharFormat::AlignMiddle);
        cursor.insertImage(format);

        if (segment.block) {
            QTextBlockFormat blockFormat = cursor.blockFormat();
            blockFormat.setAlignment(Qt::AlignHCenter);
            blockFormat.setTopMargin(2);
            blockFormat.setBottomMargin(2);
            cursor.setBlockFormat(blockFormat);
        }
    }
}

void renderIntoDocument(QTextDocument* document, const QString& markdown,
                        const Options& options) {
    if (!document) return;
    QVector<Segment> segments;
    const QString source = placeholderize(markdown, &segments);
    document->setMarkdown(source);
    injectImages(document, segments, options);
}

}  // namespace MarkdownMath
