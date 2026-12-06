#include "canvas/StrokeRenderer.h"

#include <QPainter>
#include <QPainterPath>
#include <QtMath>

namespace nsp {

StrokeRenderer::StrokeRenderer(const BrushSettings &settings)
    : m_settings(settings)
{
    rebuildBrush();
}

StrokeRenderer::~StrokeRenderer()
{
    end();
}

void StrokeRenderer::setSettings(const BrushSettings &settings)
{
    m_settings = settings;
    rebuildBrush();
}

void StrokeRenderer::rebuildBrush()
{
    const qreal diameter = qMax<qreal>(1.0, m_settings.size());
    const qreal radius = diameter / 2.0;
    const int side = qCeil(diameter) + 2;

    m_brush = QImage(side, side, QImage::Format_ARGB32_Premultiplied);
    m_brush.fill(Qt::transparent);

    QPainter p(&m_brush);
    p.setRenderHint(QPainter::Antialiasing);

    const QColor color = m_settings.color();
    const qreal hardness = m_settings.hardness();

    // Gradiente radial: centro duro -> borde suave según la dureza.
    QRadialGradient grad(side / 2.0, side / 2.0, radius);
    if (hardness >= 1.0) {
        grad.setColorAt(0.0, color);
        grad.setColorAt(1.0, color);
    } else {
        const qreal core = qMax<qreal>(0.001, hardness);
        grad.setColorAt(0.0, color);
        grad.setColorAt(core, color);
        grad.setColorAt(1.0, QColor(color.red(), color.green(), color.blue(), 0));
    }
    p.setPen(Qt::NoPen);
    p.setBrush(grad);
    p.drawEllipse(QRectF(0, 0, side, side));
    p.end();
}

void StrokeRenderer::begin(QImage &target)
{
    end(); // Un begin sin end previo dejaría el QPainter anterior perdido.
    m_target = &target;
    m_painter = new QPainter(m_target);
    m_painter->setRenderHint(QPainter::Antialiasing);
    m_active = true;
}

void StrokeRenderer::end()
{
    if (m_painter) {
        m_painter->end();
        delete m_painter;
        m_painter = nullptr;
    }
    m_active = false;
}

void StrokeRenderer::dabAt(const QPointF &p, qreal pressure)
{
    if (!m_painter)
        return;
    const auto transforms = m_symmetry.transforms();
    for (const QTransform &t : transforms)
        paintDabRaw(t.map(p), m_settings.size() / 2.0, pressure);
}

void StrokeRenderer::strokeSegment(const QPointF &a, const QPointF &b,
                                   qreal pressureA, qreal pressureB)
{
    if (!m_painter)
        return;
    const auto transforms = m_symmetry.transforms();
    for (const QTransform &t : transforms)
        strokeSegmentRaw(t.map(a), t.map(b), pressureA, pressureB);
}

void StrokeRenderer::strokeSegmentRaw(const QPointF &a, const QPointF &b,
                                      qreal pressureA, qreal pressureB)
{
    const qreal diameter = m_settings.size();
    const qreal spacing = m_settings.spacing();
    // Distancia entre dabs = fracción del diámetro.
    const qreal step = qMax<qreal>(0.001, diameter * spacing);
    const QPointF delta = b - a;
    const qreal dist = std::sqrt(delta.x() * delta.x() + delta.y() * delta.y());

    if (dist <= step) {
        paintDab((a + b) / 2.0, diameter / 2.0, (pressureA + pressureB) / 2.0);
        return;
    }

    const int steps = qMax(1, qCeil(dist / step));
    for (int i = 0; i <= steps; ++i) {
        const qreal t = qreal(i) / qreal(steps);
        const QPointF pos = a + delta * t;
        const qreal pr = pressureA + (pressureB - pressureA) * t;
        paintDab(pos, diameter / 2.0, pr);
    }
}

void StrokeRenderer::paintDab(const QPointF &center, qreal radius, qreal pressure)
{
    paintDabRaw(center, radius, pressure);
}

void StrokeRenderer::paintDabRaw(const QPointF &center, qreal radius, qreal pressure)
{
    if (!m_painter)
        return;

    qreal sizeScale = 1.0;
    qreal alphaScale = 1.0;
    if (m_settings.usePressureSize())
        sizeScale = qBound<qreal>(0.1, pressure, 1.0);
    else
        alphaScale = qBound<qreal>(0.1, pressure, 1.0);

    const qreal effectiveRadius = qMax<qreal>(0.75, radius * sizeScale);
    const qreal flow = m_settings.flow();
    const qreal opacity = m_settings.opacity() * alphaScale * flow;

    // Con alfa bloqueado el borrador no puede quitar transparencia.
    if (m_eraser && m_alphaLocked)
        return;

    // En modo goma, cada dab resta alpha del destino con DestinationOut,
    // que respeta tanto la forma suave de la brocha como la opacidad.
    // Con alfa bloqueado, pintar solo cambia color donde ya hay opacidad.
    if (m_eraser)
        m_painter->setCompositionMode(QPainter::CompositionMode_DestinationOut);
    else if (m_alphaLocked)
        m_painter->setCompositionMode(QPainter::CompositionMode_SourceAtop);

    QSizeF brushSize(m_brush.width(), m_brush.height());
    QSizeF targetSize(effectiveRadius * 2.0 + 2.0, effectiveRadius * 2.0 + 2.0);
    const qreal scale = targetSize.width() / brushSize.width();

    m_painter->setOpacity(opacity);
    m_painter->save();
    m_painter->translate(center);
    m_painter->scale(scale, scale);
    m_painter->drawImage(QPointF(-m_brush.width() / 2.0, -m_brush.height() / 2.0), m_brush);
    m_painter->restore();
    m_painter->setOpacity(1.0);

    if (m_eraser || m_alphaLocked)
        m_painter->setCompositionMode(QPainter::CompositionMode_SourceOver);
}

} // namespace nsp
