#pragma once

// ============================================================================
// MathRenderer - rasterises LaTeX math to a QImage
// ============================================================================
// Backed by JKQTMathText (thirdparty/jkqtmathtext, LGPL 2.1), which renders
// with the XITS fonts compiled into the binary (resources/xits.qrc). Unlike
// the MicroTeX vendor it replaced, XITS carries a Unicode cmap, so \sum,
// \sqrt, \pm and the Greek letters resolve to the glyphs they name.
//
// Rendering is done once per (latex, size, colour, dpr) and memoised: a note
// page can repeat the same formula many times, and parsing is the expensive
// part of the work.
// ============================================================================

#include <QColor>
#include <QImage>
#include <QString>

struct MathImage {
    QImage image;          ///< Transparent-background bitmap, device pixels.
    qreal  widthPx  = 0.0; ///< Logical width (CSS pixels).
    qreal  heightPx = 0.0; ///< Logical height, baseline included.
    qreal  depthPx  = 0.0; ///< Logical descent below the baseline.
    bool   ok       = false;
};

class MathRenderer {
public:
    /// True when the renderer is usable. Safe to call on every render.
    static bool isAvailable();

    /**
     * @brief Render one LaTeX formula.
     *
     * @param latex   LaTeX source without the surrounding $ / $$.
     * @param fontPx  Formula font size in logical pixels (match the body text).
     * @param fg      Foreground colour; pass the theme text colour so the
     *                formula reads correctly on a dark page.
     * @param dpr     Device pixel ratio of the target device.
     */
    static MathImage render(const QString& latex, int fontPx,
                            const QColor& fg, qreal dpr);

    /// Drop every cached formula (theme switch, DPI change, ...).
    static void clearCache();
};
