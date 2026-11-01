#pragma once

#include "tools/Tool.h"

#include <QImage>
#include <QPointF>

namespace nsp {

/// Degradado: arrastra para definir la línea del degradado (o el radio para
/// el radial). Lineal por defecto; con Shift se dibuja radial. El degradado
/// va del color activo del pincel hasta transparente.
class GradientTool : public Tool {
public:
    GradientTool() = default;

    QString name() const override { return QStringLiteral("Degradado"); }
    Qt::CursorShape cursor() const override { return Qt::CrossCursor; }

    void beginStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void continueStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void endStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void drawOverlay(QPainter *painter, const CanvasWidget *canvas) const override;

private:
    void paintGradient(CanvasWidget *canvas, const QPointF &start, const QPointF &end,
                       bool radial);

    bool m_active = false;
    QPointF m_start;
    QPointF m_current;
    bool m_radial = false;
    QImage m_base; ///< capa antes de empezar (para redibujar en vivo)
    QRect m_clipRect;
};

} // namespace nsp
