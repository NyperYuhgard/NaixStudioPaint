#pragma once

#include "tools/Tool.h"

#include <QImage>
#include <QPointF>

namespace nsp {

/// Clonar: Alt+clic define el origen; arrastrando se pinta una copia de la
/// zona de origen con el pincel activo. La fuente se mantiene fija durante
/// todo el trazo (instantánea al empezar).
class CloneStampTool : public Tool {
public:
    CloneStampTool() = default;

    QString name() const override { return QStringLiteral("Clonar"); }
    Qt::CursorShape cursor() const override { return Qt::CrossCursor; }

    void beginStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void continueStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void endStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void drawOverlay(QPainter *painter, const CanvasWidget *canvas) const override;

private:
    void cloneSegment(CanvasWidget *canvas, const QPointF &a, const QPointF &b,
                      qreal pressure);

    QPointF m_source = QPointF(-1, -1); ///< origen de clonado (doc coords)
    QImage m_base;                       ///< instantánea de la capa al empezar
    QPointF m_destOrigin;                ///< destino al empezar (relativo al origen)
    QPointF m_lastPos;
    qreal m_lastPressure = 1.0;
    bool m_active = false;
};

} // namespace nsp
