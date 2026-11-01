#include "tools/HandTool.h"

#include "canvas/CanvasWidget.h"

namespace nsp {

void HandTool::beginStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    Q_UNUSED(event)
    canvas->setCursor(Qt::ClosedHandCursor);
}

void HandTool::continueStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    // Los deltas llegan en coords de documento; panBy espera coords de widget.
    const QPointF widgetDelta = (event.pos - event.lastPos) * canvas->zoomFactor();
    canvas->panBy(widgetDelta);
}

void HandTool::endStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    Q_UNUSED(event)
    canvas->setCursor(Qt::OpenHandCursor);
}

} // namespace nsp
