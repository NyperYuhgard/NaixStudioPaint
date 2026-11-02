#pragma once

#include "tools/Tool.h"

#include <QPointF>
#include <QPolygonF>
#include <QVector>

namespace nsp {

/// Pluma de puntos: cada clic deja un ancla y la curva pasa suave por todas
/// ellas, sin manijas que arrastrar. Enter —o un clic sobre el primer punto—
/// pinta el trazo con el pincel activo; Esc lo descarta.
class PenTool : public Tool {
public:
    PenTool() = default;

    QString name() const override { return QStringLiteral("Pluma"); }
    Qt::CursorShape cursor() const override { return Qt::CrossCursor; }

    void beginStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void continueStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void endStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void drawOverlay(QPainter *painter, const CanvasWidget *canvas) const override;
    bool keyCommand(CanvasWidget *canvas, int key, Qt::KeyboardModifiers modifiers) override;

private:
    void commit(CanvasWidget *canvas);
    /// La curva que pasa por los puntos puestos, cortada en trozos rectos, en
    /// coordenadas de documento.
    QPolygonF smoothPolyline() const;

    QVector<QPointF> m_points;
};

} // namespace nsp
