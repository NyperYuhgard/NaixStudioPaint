#pragma once

#include <QColor>

namespace nsp {

inline QColor alphaBlend(const QColor &fg, const QColor &bg)
{
    qreal a = fg.alphaF();
    qreal inv = 1.0 - a;
    return QColor::fromRgbF(
        fg.redF() * a + bg.redF() * inv,
        fg.greenF() * a + bg.greenF() * inv,
        fg.blueF() * a + bg.blueF() * inv,
        1.0);
}

} // namespace nsp
