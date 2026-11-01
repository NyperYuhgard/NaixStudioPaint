#pragma once

#include "tools/Tool.h"

namespace nsp {

/// Gotero: toma el color promedio de un área de 3x3 píxeles (evita capturar
/// un píxel suelto con ruido) y lo asigna al color del pincel. Con Alt
/// muestrea solo la capa activa; sin Alt, el lienzo compuesto (todas las
/// capas visibles).
class EyedropperTool : public Tool {
public:
    EyedropperTool() = default;

    QString name() const override { return QStringLiteral("Gotero"); }
    Qt::CursorShape cursor() const override { return Qt::CrossCursor; }
    bool requiresUnlockedLayer() const override { return false; }

    void beginStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void continueStroke(CanvasWidget *canvas, const ToolEvent &event) override {}
    void endStroke(CanvasWidget *canvas, const ToolEvent &event) override {}
};

} // namespace nsp
