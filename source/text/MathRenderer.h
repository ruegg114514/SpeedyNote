#pragma once

// ============================================================================
// MathRenderer - MicroTeX wrapper that rasterises LaTeX math to a QImage
// ============================================================================
// MicroTeX is vendored under thirdparty/microtex. Its TeX fonts are compiled
// into the binary (src/res/font/*.def.cpp) and the actual .ttf files are
// embedded in resources.qrc under the "fonts/" prefix, which is exactly the
// path MicroTeX asks QFontDatabase for (see src/platform/qt/graphic_qt.cpp:
// a file that does not exist on disk is retried as ":/<name>").
//
// Rendering is done once per (latex, size, colour, dpr) and memoised: a note
// page can repeat the same formula many times, and MicroTeX parsing is the
// expensive part of the work.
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
    /// Lazy one-time MicroTeX initialisation. Safe to call on every render.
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
