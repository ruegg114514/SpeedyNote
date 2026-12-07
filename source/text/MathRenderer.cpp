// ============================================================================
// MathRenderer - LaTeX formula -> QImage, backed by JKQTMathText
// ============================================================================
// Two independent clipping sources had to be closed here:
//
// 1. JKQTMathText::getSize() reports the node-tree width, which can be a few
//    pixels short of where draw() actually stops (italic correction, \left/
//    \right delimiters, operator limits). Allocating the image from getSize()
//    cut the right edge off. We now draw on a generous canvas and crop to the
//    x coordinate draw() returns.
//
// 2. QTextImageHandler draws an image into the rect from QTextImageFormat,
//    and QTextEdit in WidgetWidth mode forces the document width to the
//    viewport, so an image wider than the viewport is clipped no matter what
//    width the format asks for. AiChatPanel therefore switches to NoWrap +
//    the widest formula width when a formula overflows (horizontal scroll).
//
// Contract with callers stays MathImage { image, widthPx, heightPx, depthPx }.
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

    QImage probe(1, 1, QImage::Format_ARGB32_Premultiplied);
    QPainter probePainter(&probe);
    const QSizeF size = math.getSize(probePainter);
    const double ascent = math.getAscent(probePainter);
    const double descent = math.getDescent(probePainter);
    probePainter.end();
    if (size.width() <= 0.0 || size.height() <= 0.0) return out;

    const qreal scale = qMax<qreal>(1.0, dpr);
    const qreal margin = 4.0;   // logical px of breathing room on every side

    // Draw on a canvas that is certainly large enough, then crop to the
    // extent draw() returns. This removes getSize()'s underestimate entirely
    // instead of guessing a padding value.
    const qreal canvasWidth = size.width() + qMax<qreal>(120.0, size.width() * 0.5);
    const qreal canvasHeight = qMax(size.height(), ascent + descent) + 80.0;

    QImage canvas(qCeil(canvasWidth * scale), qCeil(canvasHeight * scale),
                  QImage::Format_ARGB32_Premultiplied);
    canvas.setDevicePixelRatio(scale);
    canvas.fill(Qt::transparent);

    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.scale(scale, scale);
    painter.translate(margin, margin + ascent);
    const double xend = math.draw(painter, 0.0, 0.0, false);
    painter.end();

    const qreal contentWidth = qMax(size.width(), xend) + margin * 2.0;
    const qreal contentHeight = qMax(size.height(), ascent + descent) + margin * 2.0;
    if (contentWidth <= margin * 2.0 || contentHeight <= margin * 2.0) return out;

    QImage image = canvas.copy(0, 0, qCeil(contentWidth * scale),
                               qCeil(contentHeight * scale));
    image.setDevicePixelRatio(scale);

    out.image = image;
    out.widthPx = contentWidth;
    out.heightPx = contentHeight;
    out.depthPx = descent + margin;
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
