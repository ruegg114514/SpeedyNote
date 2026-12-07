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
#include <QHash>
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

/// How far a formula may be shrunk before it is preferred to overflow the
/// column instead. Reverted to 0.75 as requested: the "some formulas are
/// smaller" problem was a math-style bug (fixed in MarkdownMath), not this
/// threshold.
constexpr qreal kMinimumScale = 0.75;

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

/// Per-formula horizontal scroll offset, keyed by the formula source so it
/// survives a re-layout. Kept outside the QTextFormat so dragging does not
/// modify the document (which would re-lay it out mid-gesture).
QHash<QString, qreal>& offsets() {
    static QHash<QString, qreal> map;
    return map;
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

    const bool mayOverflow = format.property(AllowOverflowProperty).toBool();
    if (mayOverflow) {
        // Keep the natural size but cap the box at the column. The text around
        // it keeps wrapping normally and the formula scrolls sideways on its
        // own — nothing is shrunk and the bubble never scrolls.
        return QSizeF(available, geometry.height);
    }

    // A caller that cannot scroll (a text box) has to live with a fitted
    // formula instead.
    const qreal scale = available / geometry.width;
    return QSizeF(available, qMax<qreal>(1.0, geometry.height * scale));
}

void MathObjectInterface::drawObject(QPainter* painter, const QRectF& rect,
                                     QTextDocument*, int, const QTextFormat& format) {
    const MathSpec spec = specFor(format);
    if (spec.latex.isEmpty()) return;

    const MathGeometry geometry =
        MathRenderer::measure(spec.latex, spec.fontPx, spec.color, spec.dpr);
    if (!geometry.ok) return;

    // Draw at the natural width even when the box is only column-wide: the ink
    // is clipped to the box and shifted by this formula's own scroll offset, so
    // a formula wider than the column can be panned without touching the text.
    const QRectF natural(rect.left(), rect.top(), geometry.width, geometry.height);
    const qreal maxOffset = qMax<qreal>(0.0, geometry.width - rect.width());
    const qreal offset = qBound<qreal>(
        0.0, MathTextObject::formulaOffset(spec.latex), maxOffset);

    painter->save();
    painter->setClipRect(rect);
    painter->translate(-offset, 0.0);
    MathRenderer::paint(painter, natural, spec.latex, spec.fontPx, spec.color);
    painter->restore();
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

qreal formulaOffset(const QString& latex) {
    return offsets().value(latex, 0.0);
}

void setFormulaOffset(const QString& latex, qreal offset) {
    offsets().insert(latex, qMax<qreal>(0.0, offset));
}

QString formulaSource(const QTextFormat& format) {
    return format.property(LatexProperty).toString();
}

qreal formulaNaturalWidth(const QTextFormat& format) {
    const MathSpec spec = specFor(format);
    if (spec.latex.isEmpty()) return 0.0;
    return MathRenderer::measure(spec.latex, spec.fontPx, spec.color, spec.dpr).width;
}

}  // namespace MathTextObject
