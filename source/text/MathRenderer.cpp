// ============================================================================
// MathRenderer - LaTeX formula -> QImage, backed by JKQTMathText
// ============================================================================
// Earlier revisions wrapped MicroTeX, which addresses glyphs by TeX font
// codes while every font it ships carries a Latin/Unicode cmap. cmsy10 code
// 0x31 is Infinity in the font and \sum in the symbol table, 0x50 is a
// calligraphic P, so operators, Greek letters and radicals were drawn as
// unrelated latin glyphs (sum -> "X", sqrt -> "§", pm -> "i"). No font in
// the upstream repository (master, v0.0.1, or a Bakoma build) puts the
// expected glyph at those codes, so this is not fixable by swapping files.
//
// JKQTMathText renders with the XITS fonts it ships (Unicode cmap), and each
// symbol therefore resolves to the glyph it names. It also covers the note
// vocabulary: fractions, radicals, scripts, big operators, matrices, cases
// and aligned blocks.
//
// Contract with the callers (MarkdownMath, MarkdownNoteEntry, TextBoxObject):
// same MathImage { image, widthPx, heightPx, depthPx, ok }.
// ============================================================================

#include "MathRenderer.h"

#include <QHash>
#include <QImage>
#include <QPainter>
#include <QtMath>

#include "jkqtmathtext/jkqtmathtext.h"

namespace {

struct CacheEntry {
    QImage image;
    qreal  widthPx = 0;
    qreal  heightPx = 0;
    qreal  depthPx = 0;
};

QHash<QString, CacheEntry>& renderCache() {
    static QHash<QString, CacheEntry> cache;
    return cache;
}

QString cacheKey(const QString& latex, int fontPx, const QColor& color, qreal dpr) {
    return QStringLiteral("%1|%2|%3|%4")
        .arg(latex)
        .arg(fontPx)
        .arg(color.name(QColor::HexArgb))
        .arg(QString::number(dpr, 'f', 2));
}

}  // namespace

MathImage MathRenderer::render(const QString& latex, int fontPx, const QColor& fg,
                               qreal dpr) {
    MathImage out;
    if (latex.trimmed().isEmpty()) return out;

    const QString key = cacheKey(latex, fontPx, fg, dpr);
    auto cached = renderCache().constFind(key);
    if (cached != renderCache().constEnd()) {
        out.image = cached->image;
        out.widthPx = cached->widthPx;
        out.heightPx = cached->heightPx;
        out.depthPx = cached->depthPx;
        out.ok = true;
        return out;
    }

    JKQTMathText math;
    math.useXITS(true, true);
    math.setFontSizePixels(qMax(6, fontPx));
    math.setFontColor(fg);
    if (!math.parse(latex)) {
        return out;
    }

    // Measure on a throwaway painter: getSize/getAscent need one, and the
    // real image cannot be allocated before its size is known.
    QImage probe(1, 1, QImage::Format_ARGB32_Premultiplied);
    QPainter probePainter(&probe);
    const QSizeF size = math.getSize(probePainter);
    const double ascent = math.getAscent(probePainter);
    const double descent = math.getDescent(probePainter);
    probePainter.end();

    if (size.width() <= 0.0 || size.height() <= 0.0) return out;

    // One logical pixel of padding keeps antialiased edges and italic
    // overhangs from being clipped by the document's image rect.
    const qreal scale = qMax<qreal>(1.0, dpr);
    const int pixelWidth = qCeil(size.width() * scale) + 2;
    const int pixelHeight = qCeil((ascent + descent) * scale) + 2;

    QImage image(pixelWidth, pixelHeight, QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(scale);
    image.fill(Qt::transparent);

    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.scale(scale, scale);
    painter.translate(1.0, 1.0);
    // y is the baseline in this overload; draw() with a QPointF would treat
    // its argument as the top-left corner.
    math.draw(painter, 0.0, ascent, false);
    painter.end();

    out.image = image;
    out.widthPx = size.width() + 2;
    out.heightPx = ascent + descent + 2;
    out.depthPx = descent + 1;
    out.ok = true;

    renderCache().insert(key, CacheEntry{image, out.widthPx, out.heightPx, out.depthPx});
    while (renderCache().size() > 256) {
        renderCache().erase(renderCache().begin());
    }
    return out;
}

bool MathRenderer::isAvailable() {
    // JKQTMathText and the XITS fonts are compiled into the binary, so there
    // is nothing to probe or initialise lazily.
    return true;
}

void MathRenderer::clearCache() {
    renderCache().clear();
}
