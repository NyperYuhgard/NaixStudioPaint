#include "tools/GradientTool.h"

#include "canvas/CanvasWidget.h"
#include "core/Document.h"
#include "core/Layer.h"
#include "tools/ToolManager.h"

#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QRadialGradient>

namespace nsp {

void GradientTool::beginStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (!canvas->document())
        return;
    Layer *layer = canvas->document()->activeLayer();
    if (!layer || layer->locked())
        return;

    canvas->document()->pushUndo();
    m_active = true;
    m_start = event.pos;
    m_current = event.pos;
    m_radial = event.modifiers.testFlag(Qt::ShiftModifier);
    m_base = layer->image().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    m_clipRect = canvas->document()->hasSelection()
                     ? canvas->document()->selectionBounds()
                     : layer->image().rect();
    canvas->update();
}

void GradientTool::continueStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (!m_active)
        return;
    m_current = event.pos;
    m_radial = event.modifiers.testFlag(Qt::ShiftModifier);
    paintGradient(canvas, m_start, m_current, m_radial);
    canvas->update();
}

void GradientTool::endStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (!m_active)
        return;
    m_current = event.pos;
    m_radial = event.modifiers.testFlag(Qt::ShiftModifier);
    paintGradient(canvas, m_start, m_current, m_radial);
    m_active = false;
    canvas->update();
}

void GradientTool::paintGradient(CanvasWidget *canvas, const QPointF &start, const QPointF &end,
                                 bool radial)
{
    Layer *layer = canvas->document()->activeLayer();
    if (!layer)
        return;

    QImage img = m_base;
    const QColor color = canvas->toolManager()->brushSettings().color();
    const QColor endColor = canvas->toolManager()->brushSettings().secondaryColor();

    QPainter p(&img);
    p.setClipRect(m_clipRect);
    if (layer->alphaLocked())
        p.setCompositionMode(QPainter::CompositionMode_SourceAtop);
    if (radial) {
        const qreal radius = qMax<qreal>(1.0, QLineF(start, end).length());
        QRadialGradient g(start, radius);
        g.setColorAt(0.0, color);
        g.setColorAt(1.0, endColor);
        p.fillRect(img.rect(), g);
    } else {
        QLinearGradient g(start, end);
        g.setColorAt(0.0, color);
        g.setColorAt(1.0, endColor);
        p.fillRect(img.rect(), g);
    }
    p.end();

    layer->image() = img;
}

void GradientTool::drawOverlay(QPainter *painter, const CanvasWidget *canvas) const
{
    if (!m_active)
        return;
    painter->save();
    QPen pen(QColor(255, 255, 255, 230), 1.0, Qt::DashLine);
    painter->setPen(pen);
    painter->drawLine(canvas->documentToWidget(m_start), canvas->documentToWidget(m_current));
    painter->setBrush(Qt::white);
    painter->setPen(Qt::NoPen);
    const qreal d = 3.0;
    painter->drawRect(QRectF(canvas->documentToWidget(m_start), QSizeF(d, d)));
    painter->restore();
}

} // namespace nsp
