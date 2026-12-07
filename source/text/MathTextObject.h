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
// Formulas that fit keep their natural size. A formula wider than the column
// also keeps its natural size — it is never shrunk — but its box is capped at
// the column width and its content can be scrolled sideways on its own, so the
// text around it still wraps normally and the bubble never scrolls
// horizontally.
//
// Callers that cannot scroll (a text box drawn at a fixed size) pass
// allowOverflow = false and get a fitted formula instead.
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

/// Smallest fraction of the natural size a formula may be squeezed to. Only
/// applies when the caller passes allowOverflow = false (see formatFor()).
qreal minimumScale();

/// Build the character format that represents one formula. The format carries
/// the LaTeX source and the render options; the bitmap itself is produced (and
/// memoised by MathRenderer) while the document is laid out.
///
/// @param allowOverflow  When true a formula wider than the column keeps its
///                       natural size and becomes independently scrollable.
///                       When false it is always fitted to the column.
QTextCharFormat formatFor(const QString& latex, int fontPx, const QColor& color,
                          qreal dpr, bool allowOverflow);

/// Register the handler on @p document. Idempotent and cheap; call it after the
/// document exists and before it lays a formula out (injectImages() does).
void registerOn(QTextDocument* document);

/// Horizontal scroll offset of the formula whose source is @p latex. Non-zero
/// only for formulas wider than their column.
qreal formulaOffset(const QString& latex);

/// Move a formula's content sideways. The caller repaints the document.
void setFormulaOffset(const QString& latex, qreal offset);

/// LaTeX source carried by a formula format (empty when it is not one).
QString formulaSource(const QTextFormat& format);

/// Natural (unscaled) width of the formula in @p format, or 0 when it cannot be
/// measured or the format is not a formula.
qreal formulaNaturalWidth(const QTextFormat& format);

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
