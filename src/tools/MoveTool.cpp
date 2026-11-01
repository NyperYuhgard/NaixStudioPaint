#include "tools/MoveTool.h"

#include "canvas/CanvasWidget.h"
#include "core/Document.h"
#include "core/Layer.h"
#include "tools/ToolManager.h"

namespace nsp {

void MoveTool::beginStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (!canvas->document())
        return;
    Layer *layer = canvas->document()->activeLayer();
    if (!layer || layer->locked())
        return;

    canvas->document()->pushUndo();
    m_startPos = event.pos;
    m_startOffset = layer->offset();
}

void MoveTool::continueStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (!canvas->document())
        return;
    Layer *layer = canvas->document()->activeLayer();
    if (!layer)
        return;

    const QPointF delta = event.pos - m_startPos;
    layer->setOffset(m_startOffset + delta.toPoint());
    canvas->update();
}

void MoveTool::endStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    Q_UNUSED(event)
    canvas->update();
}

} // namespace nsp
