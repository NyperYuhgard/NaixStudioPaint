#pragma once

#include "tools/Tool.h"

#include <QImage>
#include <QPointF>

namespace nsp {

/// Smudge: arrastra la pintura como un dedo. Usa el tamaño/opacidad/presión
/// del pincel activo. Cada paso copia la zona bajo el pincel y la desplaza
/// hacia la nueva posición, acumulando el emborronado.
class SmudgeTool : public Tool {
public:
    SmudgeTool() = default;

    QString name() const override { return QStringLiteral("Dedo (Smudge)"); }
    Qt::CursorShape cursor() const override { return Qt::CrossCursor; }

    void beginStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void continueStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void endStroke(CanvasWidget *canvas, const ToolEvent &event) override;

private:
    void smearSegment(CanvasWidget *canvas, const QPointF &a, const QPointF &b, qreal pressure);

    bool m_active = false;
    QPointF m_lastPos;
    qreal m_lastPressure = 1.0;
};

} // namespace nsp
