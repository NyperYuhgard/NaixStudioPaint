#pragma once

#include "tools/Tool.h"

#include <QColor>

namespace nsp {

/// Bote de relleno: flood fill sobre la capa activa con tolerancia.
class FillTool : public Tool {
public:
    FillTool() = default;

    QString name() const override { return QStringLiteral("Relleno"); }
    Qt::CursorShape cursor() const override { return Qt::CrossCursor; }

    void beginStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void continueStroke(CanvasWidget *canvas, const ToolEvent &event) override {}
    void endStroke(CanvasWidget *canvas, const ToolEvent &event) override {}

    qreal tolerance() const { return m_tolerance; }
    void setTolerance(qreal tolerance) { m_tolerance = qBound<qreal>(0.0, tolerance, 1.0); }

private:
    qreal m_tolerance = 0.10;
};

} // namespace nsp
