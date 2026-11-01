#pragma once

#include "tools/Tool.h"

#include <QImage>
#include <QPointF>

namespace nsp {

/// Liquify: deforma los píxeles con un pincel (tamaño/dureza del pincel).
///  - Arrastrar: empuja los píxeles en la dirección del movimiento (warp).
///  - Alt: infla (empuja hacia fuera desde el centro del pincel).
///  - Ctrl: pellizca (tira hacia dentro).
class LiquifyTool : public Tool {
public:
    LiquifyTool() = default;

    QString name() const override { return QStringLiteral("Liquify"); }
    Qt::CursorShape cursor() const override { return Qt::CrossCursor; }

    void beginStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void continueStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void endStroke(CanvasWidget *canvas, const ToolEvent &event) override;

private:
    void warpStep(CanvasWidget *canvas, const QPointF &a, const QPointF &b,
                  Qt::KeyboardModifiers modifiers, qreal strength);

    bool m_active = false;
    QPointF m_lastPos;
};

} // namespace nsp
