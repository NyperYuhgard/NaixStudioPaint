#include "tools/CloneStampTool.h"

#include "canvas/CanvasWidget.h"
#include "core/Document.h"
#include "core/Layer.h"
#include "tools/SoftMask.h"
#include "tools/ToolManager.h"

#include <QImage>
#include <QPainter>

namespace nsp {

void CloneStampTool::beginStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (!canvas->document())
        return;
    Layer *layer = canvas->document()->activeLayer();
    if (!layer || layer->locked())
        return;

    // Alt+clic: definir el origen de clonado.
    if (event.modifiers.testFlag(Qt::AltModifier)) {
        m_source = event.pos;
        m_active = false;
        canvas->update();
        return;
    }
    if (m_source.x() < 0)
        return;

    canvas->document()->pushUndo();
    m_base = layer->image().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    m_destOrigin = event.pos;
    m_lastPos = event.pos;
    m_lastPressure = event.pressure;
    m_active = true;
    canvas->update();
}

void CloneStampTool::continueStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (!m_active)
        return;
    cloneSegment(canvas, m_lastPos, event.pos, event.pressure);
    m_lastPos = event.pos;
    m_lastPressure = event.pressure;
    canvas->update();
}

void CloneStampTool::endStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (!m_active)
        return;
    cloneSegment(canvas, m_lastPos, event.pos, m_lastPressure);
    m_active = false;
    canvas->update();
}

void CloneStampTool::cloneSegment(CanvasWidget *canvas, const QPointF &a, const QPointF &b,
                                  qreal pressure)
{
    Layer *layer = canvas->document()->activeLayer();
    if (!layer)
        return;

    const BrushSettings &bs = canvas->toolManager()->brushSettings();
    const qreal radius = bs.size() / 2.0;
    const qreal dist = qSqrt(QPointF::dotProduct(b - a, b - a));
    const int steps = qMax(1, qCeil(dist / qMax<qreal>(1.0, radius)));
    const QPointF stepDelta = (b - a) / qreal(steps);
    const qreal stepOp = bs.opacity() * bs.flow() * qBound<qreal>(0.0, pressure, 1.0);
    if (stepOp <= 0.001)
        return;

    const QImage mask = softBrushMask(qMax(1, qCeil(radius * 2.0)), bs.hardness());
    QImage work = layer->image().convertToFormat(QImage::Format_ARGB32_Premultiplied);

    for (int i = 1; i <= steps; ++i) {
        const QPointF dest = a + stepDelta * qreal(i);
        // Fuente relativa al destino inicial (offset fijo durante el trazo).
        const QPointF src = m_source + (dest - m_destOrigin);

        const QRectF srcRect(src.x() - radius, src.y() - radius, radius * 2.0, radius * 2.0);
        QRect srcInt = srcRect.toAlignedRect().intersected(m_base.rect());
        if (srcInt.isEmpty())
            continue;

        const QRectF dstRect(dest.x() - radius, dest.y() - radius, radius * 2.0, radius * 2.0);
        QRect dstInt = dstRect.toAlignedRect().intersected(work.rect());
        if (dstInt.isEmpty())
            continue;

        QImage blob(srcInt.size(), QImage::Format_ARGB32_Premultiplied);
        blob.fill(Qt::transparent);
        {
            QPainter pb(&blob);
            pb.setCompositionMode(QPainter::CompositionMode_Source);
            pb.drawImage(QRectF(QPointF(0, 0), QSizeF(blob.size())),
                         m_base, QRectF(srcInt));
            pb.setCompositionMode(QPainter::CompositionMode_DestinationIn);
            pb.drawImage(QRectF(QPointF(0, 0), QSizeF(blob.size())).topLeft(), mask,
                         QRectF(QPointF(0, 0), QSizeF(mask.size())));
            pb.end();
        }

        QPainter pl(&work);
        pl.setOpacity(stepOp);
        if (layer->alphaLocked())
            pl.setCompositionMode(QPainter::CompositionMode_SourceAtop);
        pl.drawImage(dstInt.topLeft(), blob);
        pl.end();
    }

    layer->image() = work;
}

void CloneStampTool::drawOverlay(QPainter *painter, const CanvasWidget *canvas) const
{
    if (m_source.x() < 0)
        return;
    const QPointF srcW = canvas->documentToWidget(m_source);
    painter->save();
    painter->setPen(QPen(QColor(255, 120, 120), 1.0, Qt::DashLine));
    const qreal c = 8.0;
    painter->drawLine(QPointF(srcW.x() - c, srcW.y()), QPointF(srcW.x() + c, srcW.y()));
    painter->drawLine(QPointF(srcW.x(), srcW.y() - c), QPointF(srcW.x(), srcW.y() + c));
    painter->drawEllipse(srcW, 3.0, 3.0);
    painter->restore();
}

} // namespace nsp
