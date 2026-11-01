#include "tools/LassoTool.h"

#include "canvas/CanvasWidget.h"
#include "core/Document.h"
#include "core/Layer.h"

#include <QPainter>
#include <QPolygon>
#include <QRegion>

namespace nsp {

void LassoTool::beginStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (!canvas->document())
        return;

    // Con una selección ya existente, un clic sobre ella (interior, borde o
    // esquina) la transforma: mover, escalar o deformar el contenido igual
    // que la herramienta Selección.
    if (m_manip.tryBeginManipulation(canvas, event)) {
        m_manipActive = true;
        m_active = false;
        m_dragging = false;
        m_lastWasClick = false;
        m_points.clear();
        return;
    }
    m_manipActive = false;

    m_modifiers = event.modifiers;
    m_dragging = false;

    if (m_active && m_lastWasClick) {
        // Modo poligonal: cada clic añade un vértice.
        m_points << event.pos;
    } else {
        // Nueva forma.
        m_active = true;
        m_points.clear();
        m_points << event.pos;
    }
    m_lastPos = event.pos;
    canvas->update();
}

void LassoTool::continueStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (m_manipActive) {
        m_manip.continueStroke(canvas, event);
        return;
    }

    if (!m_active)
        return;

    if (!m_dragging) {
        // Empezamos a dibujar a mano alzada.
        m_dragging = true;
        m_points << event.pos;
        m_lastPos = event.pos;
        canvas->update();
        return;
    }

    // Mano alzada: añadir puntos, simplificando si el segmento es corto.
    const QPointF last = m_points.last();
    if (QLineF(last, event.pos).length() > 1.5) {
        m_points << event.pos;
        m_lastPos = event.pos;
        canvas->update();
    }
}

void LassoTool::endStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (m_manipActive) {
        m_manip.endStroke(canvas, event);
        m_manipActive = false;
        return;
    }

    if (!m_active)
        return;

    if (m_dragging) {
        commit(canvas);
        m_active = false;
        m_dragging = false;
        m_lastWasClick = false;
        m_points.clear();
    } else {
        // Clic sin arrastre: en modo poligonal se acumula el vértice.
        m_lastWasClick = true;
    }
    canvas->update();
}

bool LassoTool::keyCommand(CanvasWidget *canvas, int key, Qt::KeyboardModifiers modifiers)
{
    Q_UNUSED(modifiers)
    if (!m_active) {
        // Con la selección flotando (contenido movido sin confirmar), Enter
        // confirma el movimiento igual que la herramienta Selección.
        if ((key == Qt::Key_Return || key == Qt::Key_Enter)
            && canvas->document() && canvas->document()->hasFloatingSelection()) {
            canvas->document()->commitFloating();
            canvas->update();
            return true;
        }
        return false;
    }

    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        // Cierre poligonal: unir el último punto con el primero.
        if (m_points.size() >= 2)
            m_points << m_points.first();
        commit(canvas);
        m_active = false;
        m_dragging = false;
        m_lastWasClick = false;
        m_points.clear();
        canvas->update();
        return true;
    }
    if (key == Qt::Key_Escape) {
        m_active = false;
        m_dragging = false;
        m_lastWasClick = false;
        m_points.clear();
        canvas->update();
        return true;
    }
    return false;
}

void LassoTool::commit(CanvasWidget *canvas)
{
    Document *doc = canvas->document();
    if (!doc)
        return;
    if (m_points.size() < 3)
        return;

    QPolygon poly;
    for (const QPointF &p : m_points) {
        poly << QPoint(qRound(p.x()), qRound(p.y()));
    }

    const QRegion region = QRegion(poly, Qt::OddEvenFill)
                               .intersected(QRect(QPoint(0, 0), doc->size()));

    const bool add = m_modifiers.testFlag(Qt::ShiftModifier);
    const bool sub = m_modifiers.testFlag(Qt::AltModifier);
    if (add || sub) {
        // Selección compuesta: sin contorno único, se transforma por su caja.
        doc->setSelection(add ? doc->selection() + region : doc->selection() - region);
        doc->setSelectionOutline(QPolygonF());
    } else {
        doc->setSelection(region);
        QPolygonF outline;
        for (const QPointF &p : m_points)
            outline << p;
        doc->setSelectionOutline(outline);
    }
    doc->setSelectionQuad(QPolygonF());
}

void LassoTool::drawOverlay(QPainter *painter, const CanvasWidget *canvas) const
{
    if (!m_active || m_points.size() < 2)
        return;

    painter->save();
    QPolygonF widgetPoly;
    for (const QPointF &p : m_points)
        widgetPoly << canvas->documentToWidget(p);

    QPen pen(QColor(255, 255, 255, 230), 1.0);
    if (m_dragging) {
        pen.setColor(QColor(80, 160, 255));
        pen.setStyle(Qt::SolidLine);
    }
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);
    painter->drawPolyline(widgetPoly);
    if (!m_dragging && m_points.size() >= 2) {
        painter->drawLine(widgetPoly.last(), widgetPoly.first());
    }
    painter->setBrush(Qt::white);
    painter->setPen(Qt::NoPen);
    if (!m_dragging) {
        const qreal d = 4.0;
        for (const QPointF &p : widgetPoly)
            painter->drawRect(QRectF(p.x() - d / 2.0, p.y() - d / 2.0, d, d));
    }
    painter->restore();
}

} // namespace nsp
