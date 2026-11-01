#pragma once

#include <QPointF>
#include <QTransform>

namespace nsp {

/// Configuración de simetría aplicada durante el trazo.
/// `mirrorH` refleja respecto a la vertical que pasa por `center`.
/// `mirrorV` refleja respecto a la horizontal que pasa por `center`.
/// `radialSegments` (0 = desactivado) replica el trazo rotado N veces
/// alrededor de `center` (N=2 es espejo, N=4 es simetría cuádruple…).
struct SymmetrySettings {
    bool enabled() const { return mirrorH || mirrorV || radialSegments >= 2; }

    bool mirrorH = false;
    bool mirrorV = false;
    int radialSegments = 0; ///< 0 = off; >= 2 activa simetría radial.
    QPointF center = QPointF(0, 0); ///< En coordenadas de documento.

    /// Devuelve las transformaciones de punto a aplicar por cada dab.
    /// La identidad siempre va primero.
    QVector<QTransform> transforms() const;
};

} // namespace nsp
