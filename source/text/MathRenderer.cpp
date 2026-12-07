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

/// Rasterised pages, keyed by formula + size + device ratio. See paint().
constexpr int kPaintCacheLimit = 96;

QHash<QString, CacheEntry>& renderCache() {
    static QHash<QString, CacheEntry> cache;
    return cache;
}

QHash<QString, QImage>& paintCache() {
    static QHash<QString, QImage> cache;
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

    // Display formulas arrive wrapped in $...$ (see MarkdownMath::displayLatex):
    // that wrapper is what makes the parser switch to display style. It only
    // works through the single-line parser, so any real newline in the source is
    // flattened first — LaTeX line breaks are "\\", not "\n".
    QString source = latex;
    source.replace(QLatin1Char('\n'), QLatin1Char(' '));
    // The non-template overload: the templated one cannot deduce its parser
    // argument here. LatexParser is the default, spelled out for clarity.
    if (!math->parse(source, JKQTMathText::LatexParser,
                     JKQTMathText::ParseOptions())) {
        return nullptr;
    }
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
    if (!(rect.width() > 0.0) || !(rect.height() > 0.0)) return false;

    const MathGeometry geometry = measure(latex, fontPx, fg, 1.0);
    if (!geometry.ok || geometry.width <= 0.0) return false;

    // Hold the parsed formula by value: the render cache can evict it below and
    // the iterator would then point at freed memory.
    std::shared_ptr<JKQTMathText> math;
    {
        QHash<QString, CacheEntry>& cache = renderCache();
        auto it = cache.constFind(cacheKey(latex, fontPx, fg));
        if (it == cache.constEnd() || !it->math) return false;
        math = it->math;
    }

    const qreal scale = rect.width() / geometry.width;
    if (!(scale > 0.0)) return false;

    const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
    if (!(dpr > 0.0)) return false;

    // Draw the vector tree once per (formula, size, device ratio) into a page
    // at device resolution, then blit it. Scrolling repaints the visible
    // transcript continuously and painting the node tree on every frame is what
    // made it stutter; because the cached page is rendered at the device pixel
    // ratio it is exactly as crisp as drawing the vectors each time.
    const QString key = QStringLiteral("%1|%2|%3")
        .arg(cacheKey(latex, fontPx, fg))
        .arg(qRound(rect.width() * 10))
        .arg(qRound(dpr * 100));

    QHash<QString, QImage>& surfaces = paintCache();

    auto cached = surfaces.constFind(key);
    if (cached != surfaces.constEnd()) {
        painter->drawImage(rect.topLeft(), cached.value());
        return true;
    }

    const int pixelWidth = qCeil(rect.width() * dpr);
    const int pixelHeight = qCeil(rect.height() * dpr);
    // A degenerate or absurd rect must not reach QImage/QPainter.
    if (pixelWidth <= 0 || pixelHeight <= 0
        || pixelWidth > 8192 || pixelHeight > 8192) {
        return false;
    }

    QImage image(pixelWidth, pixelHeight, QImage::Format_ARGB32_Premultiplied);
    if (image.isNull()) return false;
    image.fill(Qt::transparent);

    {
        QPainter page(&image);
        page.setRenderHint(QPainter::Antialiasing, true);
        page.setRenderHint(QPainter::TextAntialiasing, true);
        page.scale(dpr, dpr);
        // The measured box carries kBorderPx of transparent margin, so placing
        // the baseline origin at (originX, ascent) keeps every glyph strictly
        // inside the rect — antialiased edges included.
        page.translate(geometry.originX * scale, geometry.ascent * scale);
        page.scale(scale, scale);
        math->draw(page, 0.0, 0.0, false);
    }

    image.setDevicePixelRatio(dpr);
    surfaces.insert(key, image);
    // Erase without holding any iterator: QHash invalidates all of them, and a
    // stale one here is a use-after-free (this crashed while dragging the
    // panel, because every width produced a new key until the cache filled).
    while (surfaces.size() > kPaintCacheLimit) surfaces.erase(surfaces.begin());

    painter->drawImage(rect.topLeft(), image);
    return true;
}

bool MathRenderer::isAvailable() {
    // JKQTMathText and the XITS fonts are compiled into the binary, so there
    // is nothing to probe or initialise lazily.
    return true;
}

void MathRenderer::clearCache() {
    renderCache().clear();
    paintCache().clear();
}
