#include "tools/SmudgeTool.h"

#include "canvas/CanvasWidget.h"
#include "core/Document.h"
#include "core/Layer.h"
#include "tools/ToolManager.h"

#include <QImage>
#include <QPainter>
#include <QPainterPath>

namespace nsp {

void SmudgeTool::beginStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (!canvas->document())
        return;
    Layer *layer = canvas->document()->activeLayer();
    if (!layer || layer->locked())
        return;

    canvas->document()->pushUndo();
    m_active = true;
    m_lastPos = event.pos;
    m_lastPressure = event.pressure;
    canvas->update();
}

void SmudgeTool::continueStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (!m_active)
        return;
    smearSegment(canvas, m_lastPos, event.pos, event.pressure);
    m_lastPos = event.pos;
    m_lastPressure = event.pressure;
    canvas->update();
}

void SmudgeTool::endStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (!m_active)
        return;
    smearSegment(canvas, m_lastPos, event.pos, m_lastPressure);
    m_active = false;
    canvas->update();
}

void SmudgeTool::smearSegment(CanvasWidget *canvas, const QPointF &a, const QPointF &b,
                              qreal pressure)
{
    Layer *layer = canvas->document()->activeLayer();
    if (!layer)
        return;

    const BrushSettings &bs = canvas->toolManager()->brushSettings();
    const qreal radius = bs.size() / 2.0;
    const qreal flow = bs.flow();
    const qreal hardness = bs.hardness();

    const QPointF delta = b - a;
    const qreal dist = qMax<qreal>(0.0, qSqrt(QPointF::dotProduct(delta, delta)));
    const int steps = qMax(1, qCeil(dist / qMax<qreal>(1.0, radius)));
    const qreal stepOp = bs.opacity() * flow * qBound<qreal>(0.0, pressure, 1.0);
    if (stepOp <= 0.001)
        return;

    // Máscara circular suave con gradiente radial (como el pincel), en
    // ARGB32: con Grayscale8 el DestinationIn no recortaría.
    const int side = qCeil(radius * 2.0) + 2;
    QImage mask(side, side, QImage::Format_ARGB32_Premultiplied);
    mask.fill(Qt::transparent);
    {
        QPainter pm(&mask);
        pm.setRenderHint(QPainter::Antialiasing);
        QRadialGradient grad(side / 2.0, side / 2.0, radius);
        if (hardness >= 1.0) {
            grad.setColorAt(0.0, Qt::white);
            grad.setColorAt(1.0, Qt::white);
        } else {
            const qreal core = qMax<qreal>(0.001, hardness);
            grad.setColorAt(0.0, Qt::white);
            grad.setColorAt(core, Qt::white);
            grad.setColorAt(1.0, QColor(255, 255, 255, 0));
        }
        pm.setPen(Qt::NoPen);
        pm.setBrush(grad);
        pm.drawEllipse(QRectF(0, 0, side, side));
        pm.end();
    }

    QImage work = layer->image().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const QPointF stepDelta = delta / qreal(steps);

    for (int i = 1; i <= steps; ++i) {
        const QPointF p = a + stepDelta * qreal(i);
        const QRectF srcRect(p.x() - radius, p.y() - radius, radius * 2.0, radius * 2.0);
        QRect srcInt = srcRect.toAlignedRect().intersected(work.rect());
        if (srcInt.isEmpty())
            continue;

        QImage grab = work.copy(srcInt);

        // Sin contenido en la zona agarrada no hay nada que embarrar.
        bool hasContent = false;
        for (int y = 0; y < grab.height() && !hasContent; ++y) {
            const QRgb *line = reinterpret_cast<const QRgb *>(grab.constScanLine(y));
            for (int x = 0; x < grab.width(); ++x) {
                if (qAlpha(line[x]) > 5) {
                    hasContent = true;
                    break;
                }
            }
        }
        if (!hasContent)
            continue;

        // Aplicar máscara: copiar grab, recortar con máscara circular.
        const QRect maskRect(0, 0, grab.width(), grab.height());
        const QRect maskSrc = maskRect.intersected(mask.rect());
        QImage blob(grab.size(), QImage::Format_ARGB32_Premultiplied);
        blob.fill(Qt::transparent);
        {
            QPainter pb(&blob);
            pb.setCompositionMode(QPainter::CompositionMode_Source);
            pb.drawImage(0, 0, grab);
            pb.setCompositionMode(QPainter::CompositionMode_DestinationIn);
            // Dibujar la máscara ajustada al tamaño del grab.
            if (maskSrc.size() == grab.size())
                pb.drawImage(0, 0, mask);
            else
                pb.drawImage(maskRect, mask, maskSrc);
            pb.end();
        }

        const QPointF target = srcInt.topLeft() + stepDelta;
        QPainter pl(&work);
        pl.setOpacity(stepOp);
        if (layer->alphaLocked())
            pl.setCompositionMode(QPainter::CompositionMode_SourceAtop);
        else
            pl.setCompositionMode(QPainter::CompositionMode_SourceOver);
        pl.drawImage(target, blob);
        pl.end();
    }

    layer->image() = work;
}

} // namespace nsp
