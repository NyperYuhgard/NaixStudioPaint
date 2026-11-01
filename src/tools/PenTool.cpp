#include "tools/PenTool.h"

#include "canvas/CanvasWidget.h"
#include "canvas/StrokeRenderer.h"
#include "core/Document.h"
#include "core/Layer.h"
#include "tools/ToolManager.h"

#include <QLineF>
#include <QPainter>
#include <QPainterPath>

namespace nsp {

namespace {

inline QPointF mid(const QPointF &a, const QPointF &b)
{
    return QPointF((a.x() + b.x()) / 2.0, (a.y() + b.y()) / 2.0);
}

inline QPointF mirror(const QPointF &p, const QPointF &about)
{
    return QPointF(2.0 * about.x() - p.x(), 2.0 * about.y() - p.y());
}

} // namespace

void PenTool::beginStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (!canvas->document())
        return;

    if (!m_active) {
        m_active = true;
        m_anchors.clear();
        m_handles.clear();
        m_anchors << event.pos;
        m_handles << event.pos;
        canvas->update();
        return;
    }

    // Clic sobre el primer punto: cerrar y pintar.
    if (m_anchors.size() >= 2 && QLineF(event.pos, m_anchors.first()).length() <= 10.0) {
        commit(canvas);
        m_active = false;
        m_anchors.clear();
        m_handles.clear();
        canvas->update();
        return;
    }

    m_anchors << event.pos;
    m_handles << event.pos;
    canvas->update();
}

void PenTool::continueStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (!m_active || m_anchors.isEmpty())
        return;
    m_handles.last() = event.pos;
    canvas->update();
}

void PenTool::endStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    Q_UNUSED(canvas)
    Q_UNUSED(event)
}

bool PenTool::keyCommand(CanvasWidget *canvas, int key, Qt::KeyboardModifiers modifiers)
{
    Q_UNUSED(modifiers)
    if (!m_active)
        return false;
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        commit(canvas);
        m_active = false;
        m_anchors.clear();
        m_handles.clear();
        canvas->update();
        return true;
    }
    if (key == Qt::Key_Escape) {
        m_active = false;
        m_anchors.clear();
        m_handles.clear();
        canvas->update();
        return true;
    }
    return false;
}

void PenTool::commit(CanvasWidget *canvas)
{
    Layer *layer = canvas->document()->activeLayer();
    if (!layer || layer->locked())
        return;
    if (m_anchors.size() < 2)
        return;

    canvas->document()->pushUndo();

    ToolManager *tm = canvas->toolManager();
    StrokeRenderer renderer;
    renderer.setSettings(tm->brushSettings());
    renderer.setSymmetry(canvas->symmetry());
    renderer.begin(layer->image());

    QPointF prev = m_anchors.first();
    for (int i = 0; i < m_anchors.size() - 1; ++i) {
        const QPointF p0 = m_anchors[i];
        const QPointF p1 = m_anchors[i + 1];
        const bool curved = m_handles[i] != p0;
        const QPointF c1 = curved ? m_handles[i] : p0;
        const QPointF c2 = curved ? mirror(m_handles[i], p1) : p1;

        constexpr int samples = 40;
        for (int k = 1; k <= samples; ++k) {
            const qreal t = k / qreal(samples);
            const qreal u = 1.0 - t;
            const QPointF pt(u * u * u * p0.x() + 3 * u * u * t * c1.x()
                                 + 3 * u * t * t * c2.x() + t * t * t * p1.x(),
                             u * u * u * p0.y() + 3 * u * u * t * c1.y()
                                 + 3 * u * t * t * c2.y() + t * t * t * p1.y());
            renderer.strokeSegment(prev, pt, 1.0, 1.0);
            prev = pt;
        }
    }
    renderer.end();
    canvas->update();
}

void PenTool::drawOverlay(QPainter *painter, const CanvasWidget *canvas) const
{
    if (!m_active || m_anchors.isEmpty())
        return;

    painter->save();
    QPainterPath path;
    const QPointF firstW = canvas->documentToWidget(m_anchors.first());
    path.moveTo(firstW);
    for (int i = 0; i < m_anchors.size(); ++i) {
        const QPointF a = canvas->documentToWidget(m_anchors[i]);
        const QPointF h = canvas->documentToWidget(m_handles[i]);
        if (i + 1 < m_anchors.size()) {
            const QPointF n = canvas->documentToWidget(m_anchors[i + 1]);
            const bool curved = m_handles[i] != m_anchors[i];
            const QPointF c1 = curved ? h : a;
            const QPointF c2 = curved ? canvas->documentToWidget(mirror(m_handles[i], m_anchors[i + 1])) : n;
            path.cubicTo(c1, c2, n);
        }
    }

    painter->setPen(QPen(QColor(80, 160, 255), 1.0));
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(path);

    // Anclas y manijas.
    for (int i = 0; i < m_anchors.size(); ++i) {
        const QPointF a = canvas->documentToWidget(m_anchors[i]);
        const QPointF h = canvas->documentToWidget(m_handles[i]);
        painter->setPen(QPen(QColor(255, 255, 255, 200), 1.0, Qt::DashLine));
        painter->drawLine(a, h);
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(80, 160, 255));
        painter->drawRect(QRectF(a.x() - 3, a.y() - 3, 6, 6));
        painter->setBrush(Qt::white);
        painter->drawEllipse(h, 2.5, 2.5);
    }
    painter->restore();
}

} // namespace nsp
