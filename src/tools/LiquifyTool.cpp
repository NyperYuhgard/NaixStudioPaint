#include "tools/LiquifyTool.h"

#include "canvas/CanvasWidget.h"
#include "core/Document.h"
#include "core/Layer.h"
#include "tools/ToolManager.h"

#include <QImage>

namespace nsp {

void LiquifyTool::beginStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (!canvas->document())
        return;
    Layer *layer = canvas->document()->activeLayer();
    if (!layer || layer->locked())
        return;

    canvas->document()->pushUndo();
    m_active = true;
    m_lastPos = event.pos;
    canvas->update();
}

void LiquifyTool::continueStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (!m_active)
        return;
    warpStep(canvas, m_lastPos, event.pos, event.modifiers, event.pressure);
    m_lastPos = event.pos;
    canvas->update();
}

void LiquifyTool::endStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (!m_active)
        return;
    warpStep(canvas, m_lastPos, event.pos, event.modifiers, event.pressure);
    m_active = false;
    canvas->update();
}

void LiquifyTool::warpStep(CanvasWidget *canvas, const QPointF &a, const QPointF &b,
                           Qt::KeyboardModifiers modifiers, qreal strength)
{
    Layer *layer = canvas->document()->activeLayer();
    if (!layer)
        return;

    const BrushSettings &bs = canvas->toolManager()->brushSettings();
    const qreal radius = qMax<qreal>(1.0, bs.size() / 2.0);
    const qreal R2 = radius * radius;
    const QPointF delta = b - a;
    const qreal dist = qSqrt(QPointF::dotProduct(delta, delta));
    const int steps = qMax(1, qCeil(dist / qMax<qreal>(2.0, radius * 0.5)));
    const QPointF stepDelta = delta / qreal(steps);
    const qreal gain = 0.6 + 0.4 * qBound<qreal>(0.0, strength, 1.0);

    QImage img = layer->image().convertToFormat(QImage::Format_ARGB32_Premultiplied);

    for (int s = 1; s <= steps; ++s) {
        const QPointF c = a + stepDelta * qreal(s);
        QRect bounds(qFloor(c.x() - radius - 1), qFloor(c.y() - radius - 1),
                     qCeil(radius * 2.0 + 2), qCeil(radius * 2.0 + 2));
        bounds = bounds.intersected(img.rect());
        if (bounds.isEmpty())
            continue;

        // Instantánea de la zona afectada antes de deformarla.
        const QImage region = img.copy(bounds);
        const bool inflate = modifiers.testFlag(Qt::AltModifier);
        const bool pinch = modifiers.testFlag(Qt::ControlModifier);

        for (int y = bounds.top(); y <= bounds.bottom(); ++y) {
            QRgb *row = reinterpret_cast<QRgb *>(img.scanLine(y));
            const qreal dy = y + 0.5 - c.y();
            for (int x = bounds.left(); x <= bounds.right(); ++x) {
                const qreal dx = x + 0.5 - c.x();
                const qreal d2 = dx * dx + dy * dy;
                if (d2 >= R2)
                    continue;
                // Caída suave (1 - r²).
                const qreal r = qSqrt(d2) / radius;
                const qreal w = (1.0 - r * r) * gain;

                qreal sx = 0.0;
                qreal sy = 0.0;
                if (inflate || pinch) {
                    const qreal d = qMax<qreal>(0.0001, qSqrt(d2));
                    const qreal dir = inflate ? 1.0 : -1.0; // fuera / dentro
                    const qreal mag = radius * w * 0.35;
                    sx = (dx / d) * mag * dir;
                    sy = (dy / d) * mag * dir;
                } else {
                    sx = stepDelta.x() * w;
                    sy = stepDelta.y() * w;
                }

                const int srcX = x - qRound(sx);
                const int srcY = y - qRound(sy);
                if (srcX < bounds.left() || srcX > bounds.right()
                    || srcY < bounds.top() || srcY > bounds.bottom())
                    continue;
                const QRgb src = region.pixel(srcX - bounds.left(), srcY - bounds.top());
                if (layer->alphaLocked()) {
                    const int a = qAlpha(row[x]);
                    if (a == 0) {
                        row[x] = 0;
                    } else {
                        const int sa = qAlpha(src);
                        if (sa == 0) {
                            continue;
                        } else {
                            // src está premultiplicado: des-premultiplica y re-premultiplica al alfa destino.
                            row[x] = qRgba(qRed(src) * 255 / sa * a / 255,
                                           qGreen(src) * 255 / sa * a / 255,
                                           qBlue(src) * 255 / sa * a / 255, a);
                        }
                    }
                } else {
                    row[x] = src;
                }
            }
        }
    }

    layer->image() = img;
}

} // namespace nsp
