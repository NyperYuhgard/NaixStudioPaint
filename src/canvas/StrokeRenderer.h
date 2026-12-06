#pragma once

#include "canvas/SymmetrySettings.h"
#include "core/BrushSettings.h"

#include <QImage>
#include <QPointF>
#include <QVector>

namespace nsp {

/// Precomputa una imagen de pincel con dureza ajustable y la usa para
/// pintar segmentos interpolados entre puntos de entrada, gestionando
/// la opacidad/flow y la presión del lápiz.
class StrokeRenderer {
public:
    StrokeRenderer() = default;
    explicit StrokeRenderer(const BrushSettings &settings);
    /// Cierra el trazo en curso si no se llamó a end() (p. ej. pincel
    /// interrumpido por cambio de herramienta).
    ~StrokeRenderer();

    void setSettings(const BrushSettings &settings);
    const BrushSettings &settings() const { return m_settings; }

    /// true = modo goma (CompositionMode_DestinationOut).
    void setEraser(bool eraser) { m_eraser = eraser; }
    bool isEraser() const { return m_eraser; }

    /// Con alfa bloqueado solo cambia el color: la transparencia de la capa
    /// no se toca (como en Krita).
    void setAlphaLocked(bool locked) { m_alphaLocked = locked; }
    bool isAlphaLocked() const { return m_alphaLocked; }

    /// Simetría espejo/radial aplicada a cada dab. El centro debe estar
    /// en las mismas coordenadas que los puntos de trazo (buffer).
    void setSymmetry(const SymmetrySettings &symmetry) { m_symmetry = symmetry; }
    const SymmetrySettings &symmetry() const { return m_symmetry; }

    /// Prepara un trazo pintando directamente sobre `target`.
    /// IMPORTANTE: debe ser la capa real (no una copia), el QPainter
    /// detacha el QImage y modifica el objeto original vía el puntero.
    void begin(QImage &target);
    void end();

    /// Dibuja una línea de un punto a otro en coordenadas de imagen.
    /// `pressureA/B` son las presiones de los extremos (0..1).
    void strokeSegment(const QPointF &a, const QPointF &b,
                       qreal pressureA, qreal pressureB);

    /// Dibuja un único dab centrado en p.
    void dabAt(const QPointF &p, qreal pressure = 1.0);

    bool isActive() const { return m_active; }

private:
    void rebuildBrush();
    void strokeSegmentRaw(const QPointF &a, const QPointF &b,
                          qreal pressureA, qreal pressureB);
    void paintDab(const QPointF &center, qreal radius, qreal pressure);
    void paintDabRaw(const QPointF &center, qreal radius, qreal pressure);

    BrushSettings m_settings;
    SymmetrySettings m_symmetry;
    QImage m_brush;
    QImage *m_target = nullptr;
    QPainter *m_painter = nullptr;
    bool m_active = false;
    bool m_eraser = false;
    bool m_alphaLocked = false;
};

} // namespace nsp
