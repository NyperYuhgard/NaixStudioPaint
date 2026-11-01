#pragma once

#include "tools/Tool.h"

namespace nsp {

/// Herramienta Zoom: arrastrar arriba/derecha acerca, abajo/izquierda aleja.
/// El gesto lo gestiona el CanvasWidget (mismo mecanismo que Ctrl+Espacio).
class ZoomTool : public Tool {
public:
    ZoomTool() = default;

    QString name() const override { return QStringLiteral("Zoom"); }
    Qt::CursorShape cursor() const override { return Qt::SizeVerCursor; }

    void beginStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void continueStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void endStroke(CanvasWidget *canvas, const ToolEvent &event) override;
};

} // namespace nsp
