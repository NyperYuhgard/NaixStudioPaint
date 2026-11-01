#pragma once

#include "canvas/StrokeRenderer.h"
#include "tools/Tool.h"

namespace nsp {

class CanvasWidget;

/// Pincel base: ambas herramientas comparten el renderizado con dureza,
/// tamaño y presión. BrushTool pinta con el color del pincel; EraserTool
/// borra usando el modo de composición Clear.
class BrushTool : public Tool {
public:
    BrushTool() = default;

    QString name() const override { return QStringLiteral("Pincel"); }
    Qt::CursorShape cursor() const override { return Qt::CrossCursor; }

    void beginStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void continueStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void endStroke(CanvasWidget *canvas, const ToolEvent &event) override;

protected:
    virtual bool eraserMode() const { return false; }
    void startRenderer(CanvasWidget *canvas, const ToolEvent &event);

    StrokeRenderer m_renderer;
    bool m_active = false;
    qreal m_lastPressure = 1.0;
};

} // namespace nsp
