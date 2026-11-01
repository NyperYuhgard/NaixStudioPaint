#pragma once

#include "tools/Tool.h"

namespace nsp {

/// Manita: el paneo lo gestiona el CanvasWidget (arrastrar con la mano
/// activa, o con Espacio / botón central en cualquier herramienta).
class HandTool : public Tool {
public:
    HandTool() = default;

    QString name() const override { return QStringLiteral("Mano"); }
    Qt::CursorShape cursor() const override { return Qt::OpenHandCursor; }

    void beginStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void continueStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void endStroke(CanvasWidget *canvas, const ToolEvent &event) override;
};

} // namespace nsp
