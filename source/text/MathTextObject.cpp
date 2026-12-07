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
    AllowOverflowProperty,
};

/// Never shrink a formula.
///
/// A formula is one unbreakable unit: fitting it to the column costs
/// legibility in a way that re-wrapping a line of text never does, and it made
/// individual formulas visibly smaller than their neighbours. At 1.0 the object
/// always keeps its natural size and the caller widens the document instead, so
/// the view scrolls horizontally.
///
/// Only callers that cannot scroll (text boxes) still fit, by passing
/// allowOverflow = false.
constexpr qreal kMinimumScale = 1.0;

/// Everything a formula needs, pulled out of its QTextCharFormat.
struct MathSpec {
    QString latex;
    int     fontPx = 16;
    QColor  color = QColor(Qt::black);
    qreal   dpr = 1.0;
};

MathSpec specFor(const QTextFormat& format) {
    MathSpec spec;
    spec.latex = format.property(LatexProperty).toString();
    const int fontPx = format.property(FontPxProperty).toInt();
    spec.fontPx = fontPx > 0 ? fontPx : 16;
    const QColor color = format.property(ColorProperty).value<QColor>();
    if (color.isValid()) spec.color = color;
    const qreal dpr = format.property(DprProperty).toDouble();
    spec.dpr = dpr > 0.0 ? dpr : 1.0;
    return spec;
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
    const MathSpec spec = specFor(format);
    if (spec.latex.isEmpty()) return QSizeF();

    // The box is the measured painted extent, never getSize(): an
    // under-reported box is what used to clip the right edge of a formula.
    const MathGeometry geometry =
        MathRenderer::measure(spec.latex, spec.fontPx, spec.color, spec.dpr);
    if (!geometry.ok) return QSizeF();

    const qreal available = availableWidth(document);
    if (available <= 0.0 || geometry.width <= available)
        return QSizeF(geometry.width, geometry.height);

    // Wider than the column. An inline object cannot be wrapped, so fitting it
    // is the only way to keep every glyph on screen — as long as it stays
    // legible.
    const qreal scale = available / geometry.width;
    const bool mayOverflow = format.property(AllowOverflowProperty).toBool();
    if (scale < kMinimumScale && mayOverflow) {
        // Keep the natural size and let the caller widen the document: a
        // formula squeezed to 40% is unreadable, and a horizontal scrollbar is
        // the better trade there.
        return QSizeF(geometry.width, geometry.height);
    }
    return QSizeF(available, qMax<qreal>(1.0, geometry.height * scale));
}

void MathObjectInterface::drawObject(QPainter* painter, const QRectF& rect,
                                     QTextDocument*, int, const QTextFormat& format) {
    const MathSpec spec = specFor(format);
    if (spec.latex.isEmpty()) return;

    // Vector glyphs fitted to the reserved rect. The measured box carries a
    // transparent border, so the ink — antialiased edges included — stays
    // inside it and nothing is clipped.
    MathRenderer::paint(painter, rect, spec.latex, spec.fontPx, spec.color);
}

namespace MathTextObject {

qreal minimumScale() {
    return kMinimumScale;
}

QTextCharFormat formatFor(const QString& latex, int fontPx, const QColor& color,
                          qreal dpr, bool allowOverflow) {
    QTextCharFormat format;
    format.setObjectType(objectType());
    format.setProperty(LatexProperty, latex);
    format.setProperty(FontPxProperty, fontPx);
    format.setProperty(ColorProperty, color);
    format.setProperty(DprProperty, dpr);
    format.setProperty(AllowOverflowProperty, allowOverflow);
    return format;
}

void registerOn(QTextDocument* document) {
    if (!document) return;
    if (QAbstractTextDocumentLayout* layout = document->documentLayout())
        layout->registerHandler(objectType(), handler());
}

}  // namespace MathTextObject
