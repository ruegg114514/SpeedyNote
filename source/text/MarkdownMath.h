#pragma once

// ============================================================================
// MarkdownMath - LaTeX math support for the Markdown render paths
// ============================================================================
// Qt's Markdown dialect (QTextDocument::setMarkdown) has no concept of math, so
// math reaches the document as literal text. This module replaces math spans
// with placeholder tokens, lets Qt build the document, then swaps every token
// for a JKQTMathText-rendered document object.
//
// Two delimiter families are accepted, because models and note authors use
// both:
//
//   $...$ / $$...$$        - the common Markdown convention
//   \(...\) / \[...\]      - LaTeX's own delimiters. These MUST be caught
//                            here: Qt treats "\(" as an escaped "(" and would
//                            otherwise print the formula as plain source.
//
// Each span becomes a MathTextObject document object (QTextObjectInterface),
// NOT a fixed-size inline image: the object asks the handler how wide it may be
// at layout time and fits itself to the column. A formula that would have to be
// shrunk below MathTextObject::minimumScale() keeps its natural size instead,
// and injectImages() reports the document width that needs — the caller widens
// the document and the view scrolls horizontally, so long formulas stay
// readable. Callers that cannot scroll set Options::allowOverflow = false and
// always get a fitted formula.
//
// Callers keep their existing document setup (fonts, colours, text width,
// alignment); only two calls are added:
//
//   QVector<MarkdownMath::Segment> segments;
//   const QString source = MarkdownMath::placeholderize(markdown, &segments);
//   doc->setMarkdown(source);
//   ... apply fonts / alignment / width ...
//   MarkdownMath::injectImages(doc, segments, options);
//
// Fenced code blocks, inline code spans and escaped "\$" are copied verbatim,
// so a note that documents LaTeX syntax does not get its examples rendered.
// If a formula fails to render, its original source is restored instead of
// dropping it: a broken formula must never swallow the note text.
// ============================================================================

#include <QColor>
#include <QString>
#include <QVector>

class QTextDocument;

namespace MarkdownMath {

/// One math span found in the Markdown source.
struct Segment {
    QString latex;      ///< Source without the delimiters.
    QString token;      ///< Placeholder that replaces the span in the document.
    bool    block = false;  ///< True for $$...$$ / \[...\] (display) math.
    QString open;       ///< Opening delimiter, restored on render failure.
    QString close;      ///< Closing delimiter, restored on render failure.
};

/// How to render the formulas for a given document.
struct Options {
    int    fontPx = 16;          ///< Formula size, matched to the body text.
    QColor color  = Qt::black;   ///< Theme foreground colour.
    qreal  dpr    = 1.0;         ///< Device pixel ratio.
    /// When true a formula too wide to stay legible at the column width keeps
    /// its natural size and the caller widens the document (horizontal scroll).
    /// When false it is always squeezed to the column, for callers that cannot
    /// scroll (a text box drawn at a fixed size).
    bool   allowOverflow = true;
};

/**
 * @brief Replace math spans with placeholder tokens.
 *
 * @param markdown Source text.
 * @param segments Filled with one entry per detected formula (may be null).
 * @return Source with each formula replaced by a token; everything else is
 *         byte-identical, including code blocks.
 */
QString placeholderize(const QString& markdown, QVector<Segment>* segments);

/**
 * @brief Swap every placeholder token for its rendered formula object.
 *
 * Must run after the document has received the placeholderized Markdown.
 * Formulas that fail to render are restored with their original delimiters.
 *
 * The width a formula is laid out at is decided at layout time by the object
 * handler, which reads the document's text width. Set that width before calling
 * this — or let QTextEdit apply it on resize, but note that a width change alone
 * does not re-shape a document: a resizable caller must re-render its markdown
 * on a width change (see AiChatPanel / MarkdownNoteEntry).
 *
 * @return 0 when every formula fits the current text width. Otherwise the
 *         document width (logical pixels, margins excluded) that the widest
 *         "keep natural size" formula needs: set it with setTextWidth() and let
 *         the view scroll horizontally.
 */
qreal injectImages(QTextDocument* document, const QVector<Segment>& segments,
                   const Options& options);

/// Convenience helper: placeholderize, setMarkdown, apply @p textWidth (when
/// positive) and inject in one call. Applying the width between the two steps
/// matters: it is what the object handler measures against.
///
/// @return The extra document width a too-wide formula needs (see
///         injectImages()); 0 when the current width is enough.
qreal renderIntoDocument(QTextDocument* document, const QString& markdown,
                         const Options& options, qreal textWidth = -1.0);

}  // namespace MarkdownMath
