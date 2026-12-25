#pragma once

#include "tools/Tool.h"

namespace nsp {

/// Herramienta de texto: al hacer clic en el lienzo abre un diálogo para
/// escribir texto y lo pinta en la capa activa en la posición del clic.
class TextTool : public Tool {
public:
    QString name() const override { return QStringLiteral("Texto"); }
    Qt::CursorShape cursor() const override { return Qt::IBeamCursor; }
    bool requiresUnlockedLayer() const override { return true; }

    void beginStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void continueStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void endStroke(CanvasWidget *canvas, const ToolEvent &event) override;
};

} // namespace nsp
