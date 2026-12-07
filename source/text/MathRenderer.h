#pragma once

// ============================================================================
// MathRenderer - LaTeX formula metrics + vector drawing, backed by JKQTMathText
// ============================================================================
// Two halves, and the split is deliberate:
//
//  * measure() paints the formula once onto an oversized canvas and takes the
//    bounding box of the pixels that were actually painted. getSize() reports
//    the node-tree width, which is short of where draw() stops (italic
//    correction, \left/\right delimiters, stacked limits); trusting it is
//    exactly what clipped the right edge in earlier rounds. The painted extent
//    is the only measurement taken here, and it is what intrinsicSize()
//    reports.
//
//  * paint() draws the same formula as vector glyphs. JKQTMathText paints
//    through QPainter and has no intrinsic resolution — rasterising it was an
//    implementation detail inherited from the MicroTeX backend. The box from
//    measure() still bounds the ink, and paint() fits the glyphs into that
//    box with a transparent margin on every side, so the vector pass cannot
//    land outside the reserved rectangle and nothing gets clipped.
// ============================================================================

#include <QColor>
#include <QRectF>
#include <QString>

class QPainter;

/// Where a formula's ink actually sits, in logical pixels.
struct MathGeometry {
    qreal width = 0.0;    ///< Bounding width, transparent margin included.
    qreal height = 0.0;   ///< Bounding height.
    qreal ascent = 0.0;   ///< Box top edge -> baseline.
    qreal originX = 0.0;  ///< Box left edge -> baseline origin.
    bool  ok = false;
};

class MathRenderer {
public:
    /// True when the renderer is usable. Safe to call on every render.
    static bool isAvailable();

    /**
     * @brief Metrics for one formula.
     *
     * Memoised: a note page can repeat the same formula many times, and both
     * parsing and the painted-extent scan are the expensive parts.
     *
     * @param latex   LaTeX source without the surrounding $ / $$.
     * @param fontPx  Formula font size in logical pixels (match the body text).
     * @param fg      Foreground colour; pass the theme text colour.
     * @param dpr     Device pixel ratio of the target device.
     */
    static MathGeometry measure(const QString& latex, int fontPx,
                                const QColor& fg, qreal dpr);

    /**
     * @brief Draw @p latex as vector glyphs, fitted to @p rect.
     *
     * @param rect The size measure() reported (possibly scaled). The ink is
     *             fitted to it and never extends beyond it, so the caller can
     *             treat the rectangle as a hard bound.
     * @return true when something was painted.
     */
    static bool paint(QPainter* painter, const QRectF& rect, const QString& latex,
                      int fontPx, const QColor& fg);

    /// Drop every cached formula (theme switch, DPI change, ...).
    static void clearCache();
};
