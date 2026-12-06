#include "tools/PenTool.h"

#include "canvas/CanvasWidget.h"
#include "canvas/StrokeRenderer.h"
#include "core/Document.h"
#include "core/Layer.h"
#include "tools/ToolManager.h"

#include <QCursor>
#include <QLineF>
#include <QPainter>
#include <QPolygonF>

namespace nsp {

namespace {

/// Clic a esta distancia o menos del primer punto, medida en pantalla, se toma
/// por «aquí se acaba el trazo», para no depender del teclado. En píxeles del
/// widget, porque el radio de un blanco nunca depende del zoom del documento.
constexpr qreal kRadioCerrar = 10.0;

/// Desplazamiento de la capa activa: los eventos llegan en coordenadas de
/// capa, pero el lienzo mide y pinta en coordenadas de documento.
QPoint offsetCapa(const CanvasWidget *canvas)
{
    Layer *layer = canvas->document()->activeLayer();
    return layer ? layer->offset() : QPoint();
}

} // namespace

void PenTool::beginStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (!canvas->document())
        return;

    const QPointF punto = event.pos + QPointF(offsetCapa(canvas));

    // Clic sobre el primer punto: el trazo está acabado, se pinta.
    if (m_points.size() >= 2
        && QLineF(canvas->documentToWidget(punto),
                  canvas->documentToWidget(m_points.first())).length()
            <= kRadioCerrar) {
        commit(canvas);
        m_points.clear();
        canvas->update();
        return;
    }

    m_points << punto;
    canvas->update();
}

void PenTool::continueStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    Q_UNUSED(canvas)
    Q_UNUSED(event)
    // El arrastre no pinta ni mueve manijas: un punto por cada clic.
}

void PenTool::endStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    Q_UNUSED(canvas)
    Q_UNUSED(event)
}

bool PenTool::keyCommand(CanvasWidget *canvas, int key, Qt::KeyboardModifiers modifiers)
{
    Q_UNUSED(modifiers)
    if (m_points.isEmpty())
        return false;
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        commit(canvas);
        m_points.clear();
        canvas->update();
        return true;
    }
    if (key == Qt::Key_Escape) {
        m_points.clear();
        canvas->update();
        return true;
    }
    return false;
}

QPolygonF PenTool::smoothPolyline() const
{
    QPolygonF poligonal;
    const int n = m_points.size();
    if (n == 0)
        return poligonal;

    poligonal << m_points.first();
    for (int i = 0; i + 1 < n; ++i) {
        const QPointF &antes = m_points[qMax(0, i - 1)];
        const QPointF &p = m_points[i];
        const QPointF &q = m_points[i + 1];
        const QPointF &despues = m_points[qMin(n - 1, i + 2)];
        // Catmull-Rom vuelta cúbica: la tangente de cada punto apunta al vecino
        // de enfrente, así la curva pasa por el punto sin pedir manijas.
        const QPointF c1 = p + (q - antes) / 6.0;
        const QPointF c2 = q - (despues - p) / 6.0;
        // Cortado en trozos de unos cuatro píxeles, para que un trazo de todo
        // el lienzo no salga más faceteado que una lazada corta.
        const int pasos = qBound(4, int(QLineF(p, q).length() / 4.0), 32);
        for (int k = 1; k <= pasos; ++k) {
            const qreal t = k / qreal(pasos);
            const qreal u = 1.0 - t;
            poligonal << u * u * u * p + 3 * u * u * t * c1 + 3 * u * t * t * c2 + t * t * t * q;
        }
    }
    return poligonal;
}

void PenTool::commit(CanvasWidget *canvas)
{
    Document *doc = canvas->document();
    if (!doc)
        return;
    Layer *layer = doc->activeLayer();
    if (!layer || layer->locked())
        return;

    const QPointF menosOffset = -QPointF(offsetCapa(canvas));
    const QPolygonF curvado = smoothPolyline();
    if (curvado.isEmpty())
        return;

    doc->pushUndo();

    StrokeRenderer renderer;
    renderer.setSettings(canvas->toolManager()->brushSettings());
    renderer.setSymmetry(canvas->symmetry());
    renderer.setAlphaLocked(layer->alphaLocked());
    renderer.begin(layer->image());
    if (curvado.size() == 1) {
        // Un solo punto no tiene ninguna curva que muestrear: es una gota.
        renderer.dabAt(curvado.first() + menosOffset, 1.0);
    } else {
        QPointF prev = curvado.first() + menosOffset;
        for (int k = 1; k < curvado.size(); ++k) {
            const QPointF siguiente = curvado[k] + menosOffset;
            renderer.strokeSegment(prev, siguiente, 1.0, 1.0);
            prev = siguiente;
        }
    }
    renderer.end();
    // Nada de esto pasa por el arrastre, así que nadie ha invalidado el
    // aplanado: sin el aviso el trazo pintado no aparecería hasta el próximo
    // clic en el lienzo.
    canvas->notifyDocumentChanged();
}

void PenTool::drawOverlay(QPainter *painter, const CanvasWidget *canvas) const
{
    if (m_points.isEmpty())
        return;

    QPolygonF anclas;
    for (const QPointF &p : m_points)
        anclas << canvas->documentToWidget(p);
    const QPolygonF curvado = smoothPolyline();
    QPolygonF enWidget;
    for (const QPointF &p : curvado)
        enWidget << canvas->documentToWidget(p);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    const QPointF cursor = canvas->mapFromGlobal(QCursor::pos());

    // Hilo desde el último punto hasta el puntero: lo que saldría si acabara.
    painter->setPen(QPen(QColor(80, 160, 255, 150), 1.0, Qt::DashLine));
    painter->drawLine(enWidget.last(), cursor);

    painter->setPen(QPen(QColor(80, 160, 255), 1.0));
    painter->setBrush(Qt::NoBrush);
    painter->drawPolyline(enWidget);

    // Anclas. La primera se rellena cuando el puntero la tiene encima, que es
    // el gesto de dar el trazo por terminado.
    const bool cerca_del_inicio
        = m_points.size() >= 2 && QLineF(cursor, anclas.first()).length() <= kRadioCerrar;
    for (int i = 0; i < anclas.size(); ++i) {
        const QPointF &a = anclas[i];
        painter->setPen(QPen(QColor(255, 255, 255, 200), 1.0));
        painter->setBrush(i == 0 && cerca_del_inicio ? QColor(80, 160, 255) : QColor(30, 30, 32));
        painter->drawRect(QRectF(a.x() - 3.5, a.y() - 3.5, 7.0, 7.0));
    }
    painter->restore();
}

} // namespace nsp
