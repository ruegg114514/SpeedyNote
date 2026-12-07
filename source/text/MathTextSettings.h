#pragma once

// ============================================================================
// MathTextSettings - how large formulas are drawn relative to the body text
// ============================================================================
// A CJK glyph fills its em box; a Latin formula does not. At the same pixel
// size the x-height of a formula is roughly half the visual height of the
// Chinese text beside it, which reads as "the formula is too small" even
// though both use the same nominal size.
//
// The renderer therefore multiplies the body font size by this factor instead
// of guessing, and the factor is persisted so it can be tuned per device and
// per taste (a tablet with a stylus is a different viewing distance than a
// desktop monitor).
// ============================================================================

#include <QSettings>
#include <QString>
#include <QtGlobal>
#include <QtMath>

struct MathTextSettings {
    /// Formula size as a multiple of the body font size. 1.0 = same nominal
    /// size as the text (which looks small next to CJK), 1.2 is the default.
    qreal fontScale = 1.2;

    static MathTextSettings& instance() {
        static MathTextSettings s;
        return s;
    }

    void load() {
        QSettings s(QStringLiteral("SpeedyNote"), QStringLiteral("App"));
        s.beginGroup(QStringLiteral("math"));
        fontScale = s.value(QStringLiteral("fontScale"), fontScale).toDouble();
        s.endGroup();
        clamp();
    }

    void save() const {
        QSettings s(QStringLiteral("SpeedyNote"), QStringLiteral("App"));
        s.beginGroup(QStringLiteral("math"));
        s.setValue(QStringLiteral("fontScale"), fontScale);
        s.endGroup();
    }

    void clamp() { fontScale = qBound(0.8, fontScale, 2.0); }

    /// Pixel size for a formula drawn beside @p bodyPx text.
    int fontPxFor(int bodyPx) const {
        return qMax(6, qRound(bodyPx * fontScale));
    }
};

inline MathTextSettings& mathTextSettings() {
    return MathTextSettings::instance();
}
