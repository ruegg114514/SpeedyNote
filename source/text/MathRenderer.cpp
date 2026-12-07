// ============================================================================
// MathRenderer - LaTeX formula -> QImage, backed by JKQTMathText
// ============================================================================
// Clipping history, and why this version does not trust reported sizes:
//
//  * MicroTeX (the original backend) addressed glyphs by TeX font codes that
//    none of its fonts carried, so symbols came out as random latin glyphs.
//  * JKQTMathText::getSize() reports the node-tree width, which is short of
//    where draw() actually stops (italic correction, \left/\right delimiters,
//    operator limits). Allocating the image from getSize() cut the right edge.
//  * Cropping to the x coordinate draw() returns still clipped tall formulas
//    (stacked limits) and a few wide ones, because the returned extent is not
//    the painted extent either.
//
// So this renderer measures nothing: it paints onto a canvas that is
// deliberately larger than any estimate, then crops to the bounding box of
// the actually painted (non-transparent) pixels. What was drawn is exactly
// what ends up in the image, at 1:1 pixel scale (no devicePixelRatio games
// with QTextImageHandler, which ignored it and drew the raw pixel size).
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

/// Bounding box of all pixels with alpha above @p threshold, in image pixels.
QRect paintedBounds(const QImage& image, int threshold = 6) {
    int left = image.width();
    int right = -1;
    int top = image.height();
    int bottom = -1;
    for (int y = 0; y < image.height(); ++y) {
        const QRgb* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            if (qAlpha(line[x]) > threshold) {
                if (x < left) left = x;
                if (x > right) right = x;
                if (y < top) top = y;
                if (y > bottom) bottom = y;
            }
        }
    }
    if (right < left || bottom < top) return QRect();
    return QRect(QPoint(left, top), QPoint(right, bottom));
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

    QImage probe(1, 1, QImage::Format_ARGB32_Premultiplied);
    QPainter probePainter(&probe);
    const QSizeF reported = math.getSize(probePainter);
    const double ascent = math.getAscent(probePainter);
    const double descent = math.getDescent(probePainter);
    probePainter.end();

    // A generous canvas: 1.6x the reported width/height plus 160px, so items
    // that overhang or stack (limits, enlarged delimiters, tall cases) still
    // fit and we can crop to the painted box afterwards.
    const qreal pad = 10.0;

    // Supersample for the device. A 1:1 bitmap gets upscaled by Qt when the
    // object is painted on a high-DPI tablet, which is why formulas came out
    // softer than the surrounding text (that one is a vector font). Rendering
    // at dpr and letting Qt scale it back down keeps the glyph edges. Capped
    // at 2x so a dense matrix does not explode the canvas.
    const qreal renderScale = qBound<qreal>(1.0, dpr, 2.0);

    const qreal canvasWidth = qMax<qreal>(reported.width() * 1.6 + 160.0, 320.0);
    const qreal canvasHeight = qMax<qreal>(reported.height() * 1.6 + 160.0,
                                           (ascent + descent) * 1.6 + 160.0);

    QImage canvas(qCeil(canvasWidth * renderScale),
                  qCeil(canvasHeight * renderScale),
                  QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);

    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.scale(renderScale, renderScale);
    painter.translate(pad, pad + ascent);
    math.draw(painter, 0.0, 0.0, false);
    painter.end();

    QRect bounds = paintedBounds(canvas);
    if (bounds.isEmpty()) return out;

    // Keep a small transparent border so overhanging antialiased pixels are not
    // clipped by the image edge when Qt draws it. The border is in device
    // pixels now, so scale it.
    const int border = qCeil(2.0 * renderScale);
    bounds.adjust(-border, -border, border, border);
    bounds = bounds.intersected(canvas.rect());

    QImage image = canvas.copy(bounds);

    out.image = image;
    out.widthPx = bounds.width() / renderScale;
    out.heightPx = bounds.height() / renderScale;
    out.depthPx = qMax<qreal>(0.0, (pad + ascent) - bounds.top() / renderScale);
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
