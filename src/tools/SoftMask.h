#pragma once

#include <QImage>
#include <QtGlobal>

namespace nsp {

/// Máscara de pincel blanda para herramientas que mezclan o desplazan
/// píxeles (smudge, liquify, clonar). `diameter` es el tamaño del pincel en
/// píxeles; `hardness` 0..1 controla la caída del borde. Es blanco puro con
/// la caída en el alfa, lista para CompositionMode_DestinationIn: en
/// Grayscale8 Qt la convertiría a un blanco opaco y la máscara no recortaría
/// nada.
inline QImage softBrushMask(int diameter, qreal hardness)
{
    const int d = qMax(1, diameter);
    QImage mask(d, d, QImage::Format_ARGB32_Premultiplied);
    mask.fill(Qt::transparent);
    const qreal r = d / 2.0;
    const qreal inner = r * qBound<qreal>(0.0, hardness, 1.0);
    for (int y = 0; y < d; ++y) {
        QRgb *row = reinterpret_cast<QRgb *>(mask.scanLine(y));
        for (int x = 0; x < d; ++x) {
            const qreal dx = x + 0.5 - r;
            const qreal dy = y + 0.5 - r;
            const qreal dist = qSqrt(dx * dx + dy * dy);
            if (dist >= r)
                continue;
            qreal t = qBound<qreal>(0.0, (r - dist) / qMax<qreal>(0.5, r - inner), 1.0);
            const int a = qRound(255.0 * t * (3.0 - 2.0 * t)); // suavizado hermite
            row[x] = QRgb(quint32(a) * 0x01010101u);            // blanco premultiplicado
        }
    }
    return mask;
}

} // namespace nsp
