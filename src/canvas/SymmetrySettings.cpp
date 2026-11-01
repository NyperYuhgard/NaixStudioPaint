#include "canvas/SymmetrySettings.h"

namespace nsp {

QVector<QTransform> SymmetrySettings::transforms() const
{
    QVector<QTransform> result;
    result.append(QTransform());

    if (radialSegments >= 2) {
        const qreal step = 360.0 / radialSegments;
        for (int k = 1; k < radialSegments; ++k) {
            QTransform t;
            t.translate(center.x(), center.y());
            t.rotate(k * step);
            t.translate(-center.x(), -center.y());
            result.append(t);
        }
    }

    if (mirrorH) {
        QTransform t;
        t.translate(center.x(), center.y());
        t.scale(-1, 1);
        t.translate(-center.x(), -center.y());
        result.append(t);
    }

    if (mirrorV) {
        QTransform t;
        t.translate(center.x(), center.y());
        t.scale(1, -1);
        t.translate(-center.x(), -center.y());
        result.append(t);
    }
    return result;
}

} // namespace nsp
