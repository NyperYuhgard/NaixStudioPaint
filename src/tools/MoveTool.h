#pragma once

#include "tools/Tool.h"

#include <QPointF>

namespace nsp {

class Document;

/// Herramienta de movimiento: arrastra la capa activa desplazando su offset.
class MoveTool : public Tool {
public:
    QString name() const override { return QStringLiteral("Mover"); }
    Qt::CursorShape cursor() const override { return Qt::SizeAllCursor; }
    bool requiresUnlockedLayer() const override { return true; }

    void beginStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void continueStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void endStroke(CanvasWidget *canvas, const ToolEvent &event) override;

private:
    QPointF m_startPos;
    QPoint m_startOffset;
};

} // namespace nsp
