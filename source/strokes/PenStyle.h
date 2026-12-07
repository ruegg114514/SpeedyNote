#pragma once

// ============================================================================
// PenStyle - pressure-to-width profile
// ============================================================================
// Ported from X2Note's Stroke.kt (whose curve in turn comes from the X2 stock
// reader's PressToPenWidth.getPress). SpeedyNote used to scale width linearly
// with pressure, which makes light strokes vanish and heavy strokes uniformly
// fat; these two profiles give the pen a "press and release" feel instead.
//
//   Fountain  - 0.8155 p + 0.1841: 18% of full width at the lightest touch.
//               A fast stroke tapers at both ends simply because pressure
//               falls off there, which is the look the stock reader calls 钢笔.
//   Ballpoint - the stock reader's degree-12 polynomial, normalised so a
//               full-pressure sample is exactly the nominal thickness, with a
//               0.72 floor so thin strokes stay visible.
//
// The curve is applied at render time (VectorLayer, live ink tail, PDF
// export), so stored pressure stays the raw (floored) sensor value and old
// documents keep their data intact.
// ============================================================================

#include <QString>
#include <QtGlobal>

enum class PenStyle {
    Fountain,   ///< 钢笔: steep linear curve, tapers at both ends
    Ballpoint   ///< 中性笔: polynomial curve with a high floor
};

/// Width multiplier for one pressure sample, in [0.18, 1.0].
inline qreal penPressureGain(qreal pressure, PenStyle style) {
    const qreal p = qBound(0.0, pressure, 1.0);

    if (style == PenStyle::Fountain) {
        return 0.8155 * p + 0.1841;
    }

    const qreal p2 = p * p;
    const qreal p4 = p2 * p2;
    const qreal p6 = p4 * p2;
    const qreal p8 = p4 * p4;
    const qreal p10 = p8 * p2;
    const qreal p12 = p8 * p4;
    const qreal raw = -14.723 * p12 + 49.995 * p10 - 67.059 * p8
                    + 45.536 * p6 - 17.045 * p4 + 4.2036 * p2 + 0.0862;
    // raw(1.0) == 0.9938: divide so full pressure is exactly the nominal
    // thickness, then apply the stock reader's minimum-width floor.
    return qBound<qreal>(0.72, raw / 0.9938, 1.0);
}

inline QString penStyleToString(PenStyle style) {
    return style == PenStyle::Ballpoint ? QStringLiteral("ballpoint")
                                        : QStringLiteral("fountain");
}

inline PenStyle penStyleFromString(const QString& name) {
    return name.compare(QLatin1String("ballpoint"), Qt::CaseInsensitive) == 0
        ? PenStyle::Ballpoint
        : PenStyle::Fountain;
}
