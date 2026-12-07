// ============================================================================
// MathRenderer - LaTeX formula metrics + vector drawing, backed by JKQTMathText
// ============================================================================
// See the header for the measurement / drawing split. Short version: the
// bounds come from the pixels that were actually painted (never from
// getSize(), which under-reports and clipped formulas in earlier rounds), and
// drawing is vector, fitted strictly inside those bounds.
// ============================================================================

#include "MathRenderer.h"

#include <QHash>
#include <QImage>
#include <QPainter>
#include <QtMath>

#include <memory>

#include "jkqtmathtext/jkqtmathtext.h"

namespace {

/// The painted-extent scan runs at this multiple of the logical size, so the
/// resulting logical box is not rounded off by a whole pixel.
constexpr qreal kMeasureScale = 2.0;

/// Transparent margin kept around the ink inside the reported box. The vector
/// pass lands its antialiased edges half a pixel out, and this absorbs that —
/// it is what makes "the ink never leaves the reserved rectangle" true.
constexpr qreal kBorderPx = 1.5;

/// Parsing and the extent scan are memoised; a note page repeats formulas.
constexpr int kCacheLimit = 256;

struct CacheEntry {
    std::shared_ptr<JKQTMathText> math;
    MathGeometry geometry;
};

QHash<QString, CacheEntry>& renderCache() {
    static QHash<QString, CacheEntry> cache;
    return cache;
}

QString cacheKey(const QString& latex, int fontPx, const QColor& color) {
    return QStringLiteral("%1|%2|%3")
        .arg(latex)
        .arg(fontPx)
        .arg(color.name(QColor::HexArgb));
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

std::shared_ptr<JKQTMathText> createMath(const QString& latex, int fontPx,
                                         const QColor& fg) {
    auto math = std::make_shared<JKQTMathText>();
    math->useXITS(true, true);
    math->setFontSizePixels(qMax(6, fontPx));
    math->setFontColor(fg);
    if (!math->parse(latex)) return nullptr;
    return math;
}

}  // namespace

MathGeometry MathRenderer::measure(const QString& latex, int fontPx,
                                   const QColor& fg, qreal dpr) {
    Q_UNUSED(dpr);  // The extent scan uses a fixed supersampling factor.

    MathGeometry result;
    if (latex.trimmed().isEmpty()) return result;

    QHash<QString, CacheEntry>& cache = renderCache();
    const QString key = cacheKey(latex, fontPx, fg);

    std::shared_ptr<JKQTMathText> math;
    auto cached = cache.constFind(key);
    if (cached != cache.constEnd()) {
        if (cached->geometry.ok) return cached->geometry;
        math = cached->math;
    }
    if (!math) math = createMath(latex, fontPx, fg);
    if (!math) return result;

    QImage probe(1, 1, QImage::Format_ARGB32_Premultiplied);
    QPainter probePainter(&probe);
    const QSizeF reported = math->getSize(probePainter);
    const double ascent = math->getAscent(probePainter);
    const double descent = math->getDescent(probePainter);
    probePainter.end();

    // A generous canvas: 1.6x the reported width/height plus 160px, so items
    // that overhang or stack (limits, enlarged delimiters, tall cases) still
    // fit and we can crop to the painted box afterwards.
    const qreal pad = 10.0;
    const qreal canvasWidth = qMax<qreal>(reported.width() * 1.6 + 160.0, 320.0);
    const qreal canvasHeight = qMax<qreal>(reported.height() * 1.6 + 160.0,
                                           (ascent + descent) * 1.6 + 160.0);

    QImage canvas(qCeil(canvasWidth * kMeasureScale),
                  qCeil(canvasHeight * kMeasureScale),
                  QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);

    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.scale(kMeasureScale, kMeasureScale);
    painter.translate(pad, pad + ascent);
    math->draw(painter, 0.0, 0.0, false);
    painter.end();

    QRect bounds = paintedBounds(canvas);
    if (bounds.isEmpty()) return result;

    const int border = qCeil(kBorderPx * kMeasureScale);
    bounds.adjust(-border, -border, border, border);
    bounds = bounds.intersected(canvas.rect());

    result.width = bounds.width() / kMeasureScale;
    result.height = bounds.height() / kMeasureScale;
    result.ascent = (pad + ascent) - bounds.top() / kMeasureScale;
    result.originX = pad - bounds.left() / kMeasureScale;
    result.ok = result.width > 0.0 && result.height > 0.0;

    cache.insert(key, CacheEntry{math, result});
    while (cache.size() > kCacheLimit) cache.erase(cache.begin());
    return result;
}

bool MathRenderer::paint(QPainter* painter, const QRectF& rect, const QString& latex,
                         int fontPx, const QColor& fg) {
    if (!painter || latex.trimmed().isEmpty()) return false;

    const MathGeometry geometry = measure(latex, fontPx, fg, 1.0);
    if (!geometry.ok) return false;

    QHash<QString, CacheEntry>& cache = renderCache();
    auto it = cache.find(cacheKey(latex, fontPx, fg));
    if (it == cache.end() || !it->math) return false;

    const qreal scale = rect.width() / geometry.width;
    if (scale <= 0.0) return false;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::TextAntialiasing, true);
    // The measured box carries kBorderPx of transparent margin, so placing the
    // baseline origin at (originX, ascent) inside the rect keeps every glyph
    // strictly inside it — antialiased edges included.
    painter->translate(rect.left() + geometry.originX * scale,
                       rect.top() + geometry.ascent * scale);
    painter->scale(scale, scale);
    it->math->draw(*painter, 0.0, 0.0, false);
    painter->restore();
    return true;
}

bool MathRenderer::isAvailable() {
    // JKQTMathText and the XITS fonts are compiled into the binary, so there
    // is nothing to probe or initialise lazily.
    return true;
}

void MathRenderer::clearCache() {
    renderCache().clear();
}
