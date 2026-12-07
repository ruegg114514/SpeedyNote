// ============================================================================
// MathTextObject - LaTeX formulas as document objects, not inline images
// ============================================================================
// See the header for why this exists. The handler is the only place that
// decides how wide a formula may be, and it decides it from the document's
// text width at layout time instead of from a guess made before insertion.
// ============================================================================

#include "MathTextObject.h"

#include "MathRenderer.h"

#include <QAbstractTextDocumentLayout>
#include <QPainter>
#include <QTextDocument>
#include <QtGlobal>

namespace MathTextObject {

int objectType() {
    // Anything at or above QTextFormat::UserObject is ours to define.
    return static_cast<int>(QTextFormat::UserObject) + 0x4D54;  // 'MT'
}

}  // namespace MathTextObject

namespace {

enum Property {
    // Deliberately a different offset from objectType(): both spaces start at
    // 0x100000, so identical numbers would invite confusion later.
    LatexProperty = QTextFormat::UserProperty + 0x4D50,
    FontPxProperty,
    ColorProperty,
    DprProperty,
};

MathImage renderFor(const QTextFormat& format) {
    const QString latex = format.property(LatexProperty).toString();
    if (latex.isEmpty()) return MathImage{};

    const int fontPx = format.property(FontPxProperty).toInt();
    const QColor color = format.property(ColorProperty).value<QColor>();
    const qreal dpr = format.property(DprProperty).toDouble();

    return MathRenderer::render(latex, fontPx > 0 ? fontPx : 16,
                                color.isValid() ? color : QColor(Qt::black),
                                dpr > 0.0 ? dpr : 1.0);
}

/// Width one line may use, or <= 0 when the document does not wrap at all.
qreal availableWidth(QTextDocument* document) {
    if (!document) return 0.0;
    const qreal textWidth = document->textWidth();
    if (textWidth <= 0.0) return 0.0;
    // QTextDocument lays content inside textWidth minus its two margins.
    return textWidth - 2.0 * document->documentMargin() - 2.0;
}

MathObjectInterface* handler() {
    // Leaked on purpose: QAbstractTextDocumentLayout keeps a raw pointer to the
    // handler and documents may outlive static destruction.
    static MathObjectInterface* instance = new MathObjectInterface();
    return instance;
}

}  // namespace

QSizeF MathObjectInterface::intrinsicSize(QTextDocument* document, int,
                                         const QTextFormat& format) {
    const MathImage image = renderFor(format);
    if (!image.ok || image.widthPx <= 0.0 || image.heightPx <= 0.0) return QSizeF();

    const qreal available = availableWidth(document);
    if (available <= 0.0 || image.widthPx <= available)
        return QSizeF(image.widthPx, image.heightPx);

    // Wider than the column. An inline object cannot be wrapped and a
    // QTextDocument does not scale images, so clipping would be the only other
    // outcome; fitting it keeps every glyph on screen.
    const qreal scale = available / image.widthPx;
    return QSizeF(available, qMax<qreal>(1.0, image.heightPx * scale));
}

void MathObjectInterface::drawObject(QPainter* painter, const QRectF& rect,
                                     QTextDocument*, int, const QTextFormat& format) {
    const MathImage image = renderFor(format);
    if (!image.ok) return;

    painter->save();
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter->drawImage(rect, image.image);
    painter->restore();
}

namespace MathTextObject {

QTextCharFormat formatFor(const QString& latex, int fontPx, const QColor& color,
                          qreal dpr) {
    QTextCharFormat format;
    format.setObjectType(objectType());
    format.setProperty(LatexProperty, latex);
    format.setProperty(FontPxProperty, fontPx);
    format.setProperty(ColorProperty, color);
    format.setProperty(DprProperty, dpr);
    return format;
}

void registerOn(QTextDocument* document) {
    if (!document) return;
    if (QAbstractTextDocumentLayout* layout = document->documentLayout())
        layout->registerHandler(objectType(), handler());
}

}  // namespace MathTextObject
