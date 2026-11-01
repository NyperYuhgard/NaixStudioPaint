#include "canvas/StrokeSmoother.h"

namespace nsp {

void StrokeSmoother::reset(const QPointF &pos, qreal pressure)
{
    m_lastPressure = pressure;
    if (m_strength <= 0) {
        m_buffer.clear();
        return;
    }
    // Rellenar el buffer con la posición inicial para evitar el "salto"
    // inicial al empezar un trazo.
    const int n = qMin(m_strength, kMaxLatency);
    m_buffer.clear();
    for (int i = 0; i < n; ++i)
        m_buffer.push_back(pos);
}

QPointF StrokeSmoother::push(const QPointF &pos)
{
    if (m_strength <= 0)
        return pos;

    const int latency = qMin(m_strength, kMaxLatency);
    m_buffer.push_back(pos);
    if (m_buffer.size() > latency)
        m_buffer.remove(0);

    // Media ponderada: los puntos recientes pesan más.
    const int n = m_buffer.size();
    QPointF sum;
    qreal weightSum = 0.0;
    for (int i = 0; i < n; ++i) {
        const qreal w = qreal(i + 1) / qreal(n); // 1/n .. 1
        sum += m_buffer[i] * w;
        weightSum += w;
    }
    return sum / weightSum;
}

} // namespace nsp
