#include "tools/SelectTool.h"

#include "canvas/CanvasWidget.h"
#include "core/Document.h"
#include "core/Layer.h"

#include <QLineF>

namespace nsp {

namespace {

QPointF edgeMidpoint(const QPolygonF &quad, int edgeIndex)
{
    // edges: 0=T, 1=R, 2=B, 3=L
    switch (edgeIndex) {
    case 0:
        return (quad[0] + quad[1]) / 2.0;
    case 1:
        return (quad[1] + quad[2]) / 2.0;
    case 2:
        return (quad[2] + quad[3]) / 2.0;
    case 3:
        return (quad[3] + quad[0]) / 2.0;
    }
    return quad[0];
}

} // namespace

int SelectTool::hitTest(const CanvasWidget *canvas, const QPointF &docPos) const
{
    if (m_quad.size() != 4)
        return -1;

    const qreal grab = 12.0 / canvas->zoomFactor();

    for (int i = 0; i < 4; ++i) {
        if (QLineF(docPos, m_quad[i]).length() <= grab)
            return i;
    }
    for (int i = 0; i < 4; ++i) {
        if (QLineF(docPos, edgeMidpoint(m_quad, i)).length() <= grab)
            return 4 + i;
    }
    if (m_quad.size() == 4 && m_quad.containsPoint(docPos, Qt::OddEvenFill))
        return 8;
    return -1;
}

static QPointF toDocPos(CanvasWidget *canvas, const QPointF &layerPos)
{
    if (!canvas || !canvas->document()) return layerPos;
    const Layer *layer = canvas->document()->activeLayer();
    const QPoint off = layer ? layer->offset() : QPoint();
    return layerPos + off;
}

void SelectTool::beginStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    Document *doc = canvas->document();
    if (!doc)
        return;

    // La selección vive en coordenadas de documento; el evento llega en coords
    // de capa (puede haber offset si la capa fue movida).
    ToolEvent docEvent = event;
    docEvent.pos = toDocPos(canvas, event.pos);
    docEvent.lastPos = toDocPos(canvas, event.lastPos);

    // Un clic sobre la selección existente (flotante o aún no cortada) la
    // transforma; un clic fuera la confirma y empieza un marco nuevo.
    if (tryBeginManipulation(canvas, docEvent))
        return;

    if (doc->hasFloatingSelection())
        doc->commitFloating();
    doc->clearSelection();
    m_mode = Mode::Marquee;
    m_anchor = docEvent.pos;
    m_lastPos = docEvent.pos;
    doc->setSelection(QRegion(QRect(docEvent.pos.toPoint(), docEvent.pos.toPoint())));
    canvas->update();
}

bool SelectTool::tryBeginManipulation(CanvasWidget *canvas, const ToolEvent &event)
{
    Document *doc = canvas->document();
    if (!doc || !doc->hasSelection())
        return false;

    if (doc->hasFloatingSelection()) {
        m_origQuad = doc->floatingOrigQuad();
        m_quad = doc->floatingQuad();
    } else {
        // Selección normal sin transformar: cortar el contenido y hacerlo
        // flotar por primera vez (la capa queda con el recorte).
        if (!doc->beginFloating())
            return false;
        m_origQuad = doc->floatingOrigQuad();
        m_quad = doc->floatingQuad();
    }
    if (m_quad.size() != 4)
        return false;

    const int handle = hitTest(canvas, event.pos);
    if (handle < 0)
        return false;

    Layer *layer = doc->activeLayer();
    if (!layer || layer->locked()) {
        m_mode = Mode::Idle;
        m_activeHandle = -1;
        return true;
    }

    m_activeHandle = handle;
    m_lastPos = event.pos;

    // Shift = deformación libre (esquinas y bordes independientes). Sin
    // Shift: esquinas escalan proporcionalmente, bordes en un solo eje.
    const bool shift = event.modifiers.testFlag(Qt::ShiftModifier);
    m_proportionalScale = !shift;
    if (handle == 8)
        m_mode = Mode::Move;
    else
        m_mode = shift ? Mode::Deform : Mode::Scale;

    return true;
}

void SelectTool::continueStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    const QPointF docPos = toDocPos(canvas, event.pos);

    if (m_mode == Mode::Marquee) {
        canvas->document()->setSelection(
            QRegion(QRect(m_anchor.toPoint(), docPos.toPoint()).normalized()));
        canvas->update();
        return;
    }

    if (m_mode == Mode::Move) {
        const QPointF delta = docPos - m_lastPos;
        for (QPointF &corner : m_quad)
            corner += delta;
    } else if (m_mode == Mode::Scale) {
        const int handle = m_activeHandle;
        if (handle >= 0 && handle < 4 && m_proportionalScale) {
            // Esquina: escala uniforme (misma proporción en X e Y) anclada en
            // la esquina opuesta, como en los editores de imagen.
            static const int anchorOf[4] = { 2, 3, 0, 1 }; // TL,TR,BR,BL -> opuesto
            const int anchor = anchorOf[handle];
            const QPointF origin = m_quad[handle];
            const QPointF fixed = m_quad[anchor];
            const QPointF d0 = origin - fixed;
            const QPointF d1 = event.pos - fixed;
            const qreal fx = d0.x() != 0.0 ? d1.x() / d0.x() : 1.0;
            const qreal fy = d0.y() != 0.0 ? d1.y() / d0.y() : 1.0;
            qreal factor = (qAbs(fx) + qAbs(fy)) * 0.5;
            factor = qMax<qreal>(0.05, factor);
            for (QPointF &corner : m_quad)
                corner = fixed + (corner - fixed) * factor;
        } else if (handle >= 4) {
            // borde 4..7 -> eje T,R,B,L. Se impide que el rect colapse a área
            // cero (quadToQuad fallaría y el contenido desaparecería).
            const qreal minEdge = 1.0;
            switch (handle - 4) {
            case 0: // superior
                if (docPos.y() < m_quad[2].y() - minEdge) {
                    m_quad[0].setY(docPos.y());
                    m_quad[1].setY(docPos.y());
                }
                break;
            case 1: // derecha
                if (docPos.x() > m_quad[3].x() + minEdge) {
                    m_quad[1].setX(docPos.x());
                    m_quad[2].setX(docPos.x());
                }
                break;
            case 2: // inferior
                if (docPos.y() > m_quad[0].y() + minEdge) {
                    m_quad[2].setY(docPos.y());
                    m_quad[3].setY(docPos.y());
                }
                break;
            case 3: // izquierda
                if (docPos.x() < m_quad[1].x() - minEdge) {
                    m_quad[3].setX(docPos.x());
                    m_quad[0].setX(docPos.x());
                }
                break;
            }
        }
    } else if (m_mode == Mode::Deform) {
        const int handle = m_activeHandle;
        if (handle >= 0 && handle < 4) {
            // Esquina libre (Shift): esa esquina sigue al puntero.
            m_quad[handle] = docPos;
        } else if (handle >= 4 && handle < 8) {
            // Borde libre (Shift): arrastra sus dos esquinas con el gesto,
            // manteniendo la geometría del lado (sin colapsar el cuadrilátero).
            static const int cornersOf[4][2] = { { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 } };
            const int a = cornersOf[handle - 4][0];
            const int b = cornersOf[handle - 4][1];
            const QPointF delta = docPos - m_lastPos;
            m_quad[a] += delta;
            m_quad[b] += delta;
        }
    } else {
        return;
    }

    m_lastPos = docPos;
    updatePlacement(canvas);
}

void SelectTool::updatePlacement(CanvasWidget *canvas)
{
    Document *doc = canvas->document();
    if (!doc || !doc->hasFloatingSelection() || m_quad.size() != 4)
        return;

    // El documento es quien decide si la colocación cabe: un cuadrilátero
    // partido o una proyección desbordada se rechazan, y las manijas se quedan
    // donde estaba el contenido. El gesto sigue desde ahí, así que soltar el
    // puntero hacia dentro recupera la obediencia sin tener que empezar de
    // nuevo. Sin esto, deformar demasiado una esquina basta para pedir memoria
    // de más por un polígono de millones de píxeles.
    if (!doc->setFloatingQuad(m_quad)) {
        m_quad = doc->floatingQuad();
        return;
    }

    // La selección sigue al flotante para poder agarrarla de nuevo.
    const QPolygonF current = doc->floatingCurrentOutline();
    if (doc->floatingOutline().size() >= 3) {
        doc->setSelectionOutline(current);
        doc->setSelectionQuad(QPolygonF());
        doc->setSelection(QRegion(current.toPolygon()));
    } else if (m_mode == Mode::Deform) {
        // Deformación de un rectángulo: se conserva el cuadrilátero para
        // poder volver a agarrar esquinas/bordes sin re-seleccionar.
        doc->setSelectionQuad(current);
        doc->setSelection(QRegion(current.toPolygon()));
    } else {
        doc->setSelectionQuad(QPolygonF());
        doc->setSelection(QRegion(current.boundingRect().toRect()));
    }
    canvas->update();
}

void SelectTool::endStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    const QPointF docPos = toDocPos(canvas, event.pos);
    if (m_mode == Mode::Marquee) {
        canvas->document()->setSelection(
            QRegion(QRect(m_anchor.toPoint(), docPos.toPoint()).normalized()));
    } else if (m_mode == Mode::Move || m_mode == Mode::Scale || m_mode == Mode::Deform) {
        // La colocación actual queda fijada pero el contenido SIGUE flotando:
        // la capa no se modifica hasta confirmar (Enter / clic fuera).
        updatePlacement(canvas);
    }
    m_mode = Mode::Idle;
    m_activeHandle = -1;
    canvas->update();
}

bool SelectTool::keyCommand(CanvasWidget *canvas, int key, Qt::KeyboardModifiers modifiers)
{
    Q_UNUSED(modifiers)
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        Document *doc = canvas->document();
        if (doc && doc->hasFloatingSelection()) {
            doc->commitFloating();
            canvas->update();
            return true;
        }
    }
    return false;
}

} // namespace nsp
