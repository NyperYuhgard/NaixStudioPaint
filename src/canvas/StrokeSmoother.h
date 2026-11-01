#pragma once

#include <QPointF>
#include <QVector>

namespace nsp {

/// Estabilizador de trazo estilo SAI/CSP. Mantiene una cola de puntos
/// recientes y devuelve una posición suavizada (media ponderada), lo que
/// introduce un pequeño retraso pero elimina el temblor de la mano.
///
/// Strength 0 = sin suavizado (passthrough). Con strength > 0, el punto
/// salida se calcula como el centro de gravedad de los últimos N puntos,
/// ponderado hacia el más reciente para mantener la responsividad.
class StrokeSmoother {
public:
    StrokeSmoother() = default;

    int strength() const { return m_strength; }
    void setStrength(int strength) { m_strength = qBound(0, strength, 100); }

    void reset(const QPointF &pos, qreal pressure);

    /// Introduce un nuevo punto y devuelve la posición suavizada a dibujar.
    QPointF push(const QPointF &pos);

    qreal lastPressure() const { return m_lastPressure; }
    void setLastPressure(qreal p) { m_lastPressure = p; }

private:
    int m_strength = 0;
    QVector<QPointF> m_buffer;
    static constexpr int kMaxLatency = 24;
    qreal m_lastPressure = 1.0;
};

} // namespace nsp
