#pragma once

// ============================================================================
// MarkdownMath - LaTeX math support for the Markdown render paths
// ============================================================================
// Qt's Markdown dialect (QTextDocument::setMarkdown) has no concept of math, so
// math reaches the document as literal text. This module replaces math spans
// with placeholder tokens, lets Qt build the document, then swaps every token
// for a MicroTeX-rendered image resource.
//
// Two delimiter families are accepted, because models and note authors use
// both:
//
//   $...$ / $$...$$        - the common Markdown convention
//   \(...\) / \[...\]      - LaTeX's own delimiters. These MUST be caught
//                            here: Qt treats "\(" as an escaped "(" and would
//                            otherwise print the formula as plain source.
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
 * @brief Swap every placeholder token for its rendered image.
 *
 * Must run after the document has received the placeholderized Markdown.
 * Formulas that fail to render are restored with their original delimiters.
 *
 * @return The widest formula image in logical pixels. Callers use it to set a
 *         document width that fits the widest formula: a QTextDocument clips
 *         an inline image that is wider than its text width, so a matrix or a
 *         long line would otherwise lose its right edge.
 */
qreal injectImages(QTextDocument* document, const QVector<Segment>& segments,
                   const Options& options);

/// Convenience helper: placeholderize, setMarkdown and inject in one call.
/// @return The widest formula image in logical pixels (0 when none).
qreal renderIntoDocument(QTextDocument* document, const QString& markdown,
                         const Options& options);

}  // namespace MarkdownMath
