#include "tools/ZoomTool.h"

#include "canvas/CanvasWidget.h"

namespace nsp {

void ZoomTool::beginStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    Q_UNUSED(event)
    canvas->setCursor(Qt::SizeVerCursor);
}

void ZoomTool::continueStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    Q_UNUSED(canvas)
    Q_UNUSED(event)
}

void ZoomTool::endStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    Q_UNUSED(event)
    canvas->setCursor(Qt::SizeVerCursor);
}

} // namespace nsp
