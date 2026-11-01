#pragma once

#include <QLineF>
#include <QPointF>
#include <QVector>

namespace nsp {

/// Guías de perspectiva (1, 2 o 3 puntos). Todos los puntos están en
/// coordenadas de documento. `horizonY` es la ordenada de la línea del
/// horizonte. `vanishingPoints` contiene los puntos de fuga (1..3).
class PerspectiveGuide {
public:
    enum class Mode { None, OnePoint, TwoPoint, ThreePoint };

    bool enabled() const { return m_mode != Mode::None; }
    Mode mode() const { return m_mode; }
    void setMode(Mode mode);

    void setHorizonY(qreal y) { m_horizonY = y; }
    qreal horizonY() const { return m_horizonY; }

    const QVector<QPointF> &vanishingPoints() const { return m_points; }
    QVector<QPointF> &vanishingPoints() { return m_points; }
    void setVanishingPoints(const QVector<QPointF> &points) { m_points = points; }

    /// Ajusta el número de puntos de fuga según el modo, reusando
    /// posiciones previas cuando sea posible.
    void applyMode();

    /// Devuelve `p` proyectado sobre la guía más cercana si está dentro de
    /// `tolerance` (px de documento); si no, devuelve `p` sin cambios.
    QPointF project(const QPointF &p, qreal tolerance) const;

    /// Líneas de guía a dibujar (desde el horizonte/puntos de fuga).
    void guideLines(QVector<QLineF> &out, qreal halfExtent) const;

private:
    Mode m_mode = Mode::None;
    qreal m_horizonY = 0;
    QVector<QPointF> m_points;
};

} // namespace nsp
