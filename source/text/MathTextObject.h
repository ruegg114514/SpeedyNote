#pragma once

// ============================================================================
// MathTextObject - LaTeX formulas as document objects, not inline images
// ============================================================================
// A QTextDocument lays text out to a fixed textWidth and paints through the
// view's clip rect. An inline *image* is an unbreakable atom of a fixed size:
// when it is wider than the column Qt cannot wrap it and cannot shrink it, so
// the right edge is simply clipped away. No amount of post-hoc width guessing
// fixes that, because the decision has to happen inside the layout.
//
// QTextObjectInterface is that hook. intrinsicSize() receives the document, so
// the handler can read textWidth at layout time and decide how wide the object
// is allowed to be. That removes the NoWrap / horizontal-scroll workaround, the
// "measure before the widget has a size" guess and the clipping all at once.
//
// Formulas that fit keep their natural size. A formula that is only slightly
// wider than the column is scaled down to fit. A formula that would have to be
// shrunk below minimumScale() is left at its natural size instead — the caller
// is expected to widen the document and let the view scroll horizontally, so a
// long formula stays readable rather than becoming tiny.
//
// Callers that cannot scroll (a text box drawn at a fixed size) pass
// allowOverflow = false and accept the smaller size: keeping every glyph on
// screen matters more there than the font size.
//
// NOTE: Qt only resolves intrinsicSize() while it shapes a document, and a
// change of textWidth alone does not re-shape. Callers that can be resized must
// re-render their markdown on a width change (see AiChatPanel /
// MarkdownNoteEntry); otherwise a formula keeps the size of the first layout.
// ============================================================================

#include <QAbstractTextDocumentLayout>  // also brings QTextObjectInterface
#include <QColor>
#include <QObject>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QTextCharFormat>

class QPainter;
class QTextDocument;

namespace MathTextObject {

/// Object type id registered with QAbstractTextDocumentLayout.
int objectType();

/// Smallest fraction of the natural size a formula may be squeezed to before
/// it is preferred to overflow the column instead. 1.0 would mean "never
/// scale"; 0.0 means "always scale to fit".
qreal minimumScale();

/// Build the character format that represents one formula. The format carries
/// the LaTeX source and the render options; the bitmap itself is produced (and
/// memoised by MathRenderer) while the document is laid out.
///
/// @param allowOverflow  When true the object may keep its natural width even
///                       when that overflows the column (the caller must then
///                       widen the document). When false it always fits.
QTextCharFormat formatFor(const QString& latex, int fontPx, const QColor& color,
                          qreal dpr, bool allowOverflow);

/// Register the handler on @p document. Idempotent and cheap; call it after the
/// document exists and before it lays a formula out (injectImages() does).
void registerOn(QTextDocument* document);

}  // namespace MathTextObject

/**
 * @brief QTextObjectInterface implementation for formulas.
 *
 * It is a QObject because QAbstractTextDocumentLayout::registerHandler() takes
 * a QObject* and qobject_cast<>s it to QTextObjectInterface; Q_INTERFACES is
 * what makes that cast work.
 */
class MathObjectInterface : public QObject, public QTextObjectInterface {
    Q_OBJECT
    Q_INTERFACES(QTextObjectInterface)

public:
    explicit MathObjectInterface(QObject* parent = nullptr)
        : QObject(parent) {}

    QSizeF intrinsicSize(QTextDocument* document, int posInDocument,
                         const QTextFormat& format) override;
    void drawObject(QPainter* painter, const QRectF& rect, QTextDocument* document,
                    int posInDocument, const QTextFormat& format) override;
};
