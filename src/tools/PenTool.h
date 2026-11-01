#pragma once

#include "tools/Tool.h"

#include <QPointF>
#include <QVector>

namespace nsp {

/// Pluma de curvas Bézier: clic coloca un punto, arrastrar ajusta la manija
/// de salida, Enter cierra el trazo (se pinta con el pincel activo),
/// Esc cancela. Sin arrastrar entre clics se trazan rectas.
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

    QVector<QPointF> m_anchors;
    QVector<QPointF> m_handles;
    bool m_active = false;
};

} // namespace nsp
