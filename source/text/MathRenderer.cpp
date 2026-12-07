#include "MathRenderer.h"

#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QPainter>
#include <QtMath>

#include <algorithm>
#include <cmath>

// MicroTeX's Qt platform layer is guarded by BUILD_QT; the vendored
// library target defines it privately, so this translation unit (which
// drives Graphics2D_qt directly) has to define it too.
#define BUILD_QT 1
#include "latex.h"
#include "platform/qt/graphic_qt.h"

namespace {

bool g_initAttempted = false;
bool g_initOk = false;

QHash<QString, MathImage> g_cache;
QMutex g_cacheMutex;
constexpr int kCacheLimit = 256;

/// MicroTeX stores colours as 0xAARRGGBB.
tex::color toTexColor(const QColor& c) {
    return tex::argb(c.alpha(), c.red(), c.green(), c.blue());
}

}  // namespace

bool MathRenderer::isAvailable() {
    if (!g_initAttempted) {
        g_initAttempted = true;
        try {
            // The root path only matters for optional external resource sets
            // (Cyrillic, ...). The default Latin math fonts are compiled in and
            // the .ttf files are resolved through resources.qrc, so "res" is a
            // safe value even when no res directory ships with the app.
            tex::LaTeX::init("res");
            g_initOk = true;
        } catch (...) {
            g_initOk = false;
        }
    }
    return g_initOk;
}

MathImage MathRenderer::render(const QString& latex, int fontPx,
                               const QColor& fg, qreal dpr) {
    MathImage out;
    if (!isAvailable()) return out;
    if (latex.trimmed().isEmpty() || fontPx <= 0) return out;

    const qreal scale = dpr > 0.0 ? dpr : 1.0;
    const QString key = latex + QLatin1Char('|') + QString::number(fontPx)
        + QLatin1Char('|') + fg.name(QColor::HexArgb)
        + QLatin1Char('|') + QString::number(scale, 'f', 2);

    {
        QMutexLocker locker(&g_cacheMutex);
        const auto it = g_cache.constFind(key);
        if (it != g_cache.constEnd()) return it.value();
    }

    tex::TeXRender* render = nullptr;
    try {
        render = tex::LaTeX::parse(
            latex.toStdWString(),
            0,
            static_cast<float>(fontPx),
            static_cast<float>(fontPx) * 0.35f,
            toTexColor(fg));
    } catch (...) {
        render = nullptr;
    }
    if (!render) return out;

    const int wPx = render->getWidth();
    const int hPx = render->getHeight();
    const int dPx = render->getDepth();
    if (wPx <= 0 || hPx <= 0) {
        delete render;
        return out;
    }

    QImage img(std::max(1, qCeil(wPx * scale)),
               std::max(1, qCeil(hPx * scale)),
               QImage::Format_ARGB32_Premultiplied);
    // Setting the DPR lets QPainter work in logical coordinates while the
    // backing store stays at native resolution.
    img.setDevicePixelRatio(scale);
    img.fill(Qt::transparent);

    {
        QPainter painter(&img);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::TextAntialiasing, true);
        tex::Graphics2D_qt graphics(&painter);
        render->draw(graphics, 0, 0);
    }
    delete render;

    out.image = img;
    out.widthPx = static_cast<qreal>(wPx);
    out.heightPx = static_cast<qreal>(hPx);
    out.depthPx = static_cast<qreal>(dPx);
    out.ok = true;

    {
        QMutexLocker locker(&g_cacheMutex);
        if (g_cache.size() >= kCacheLimit) g_cache.clear();
        g_cache.insert(key, out);
    }
    return out;
}

void MathRenderer::clearCache() {
    QMutexLocker locker(&g_cacheMutex);
    g_cache.clear();
}
