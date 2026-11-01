#include "canvas/PerspectiveGuide.h"

#include <QLineF>
#include <QtMath>

namespace nsp {

namespace {

QPointF projectOnLine(const QLineF &l, const QPointF &p)
{
    const qreal dx = l.dx();
    const qreal dy = l.dy();
    const qreal lenSq = dx * dx + dy * dy;
    if (lenSq <= 0.0001)
        return l.p1();
    const qreal t = ((p.x() - l.x1()) * dx + (p.y() - l.y1()) * dy) / lenSq;
    return QPointF(l.x1() + t * dx, l.y1() + t * dy);
}

} // namespace

void PerspectiveGuide::setMode(Mode mode)
{
    m_mode = mode;
    applyMode();
}

void PerspectiveGuide::applyMode()
{
    const int count = m_mode == Mode::OnePoint ? 1
                      : m_mode == Mode::TwoPoint ? 2
                      : m_mode == Mode::ThreePoint ? 3
                                                  : 0;
    // Conservar puntos existentes cuando el modo crece.
    while (m_points.size() < count)
        m_points.append(QPointF(0, m_horizonY));
    while (m_points.size() > count)
        m_points.removeLast();
}

void PerspectiveGuide::guideLines(QVector<QLineF> &out, qreal halfExtent) const
{
    if (!enabled())
        return;

    // Línea del horizonte.
    out.append(QLineF(-halfExtent, m_horizonY, halfExtent, m_horizonY));

    // Líneas desde cada punto de fuga hacia los extremos del horizonte.
    const qreal yTop = m_horizonY - halfExtent * 2.0;
    const qreal yBottom = m_horizonY + halfExtent * 2.0;
    for (const QPointF &vp : m_points) {
        out.append(QLineF(vp, QPointF(-halfExtent, yTop)));
        out.append(QLineF(vp, QPointF(halfExtent, yTop)));
        out.append(QLineF(vp, QPointF(-halfExtent, yBottom)));
        out.append(QLineF(vp, QPointF(halfExtent, yBottom)));
    }
}

QPointF PerspectiveGuide::project(const QPointF &p, qreal tolerance) const
{
    if (!enabled())
        return p;

    QVector<QLineF> lines;
    guideLines(lines, 100000.0);

    QPointF bestProj = p;
    qreal bestDist = tolerance;
    for (const QLineF &l : lines) {
        const QPointF proj = projectOnLine(l, p);
        const qreal d = QLineF(p, proj).length();
        if (d <= bestDist) {
            bestDist = d;
            bestProj = proj;
        }
    }
    return bestProj;
}

} // namespace nsp
