#include "tools/BrushTool.h"

#include "canvas/CanvasWidget.h"
#include "core/Document.h"
#include "core/Layer.h"
#include "tools/ToolManager.h"

#include <QPainter>

namespace nsp {

void BrushTool::startRenderer(CanvasWidget *canvas, const ToolEvent &event)
{
    Document *doc = canvas->document();
    Layer *layer = doc->activeLayer();
    if (!layer)
        return;

    ToolManager *tm = canvas->toolManager();
    BrushSettings settings = tm->brushSettings();
    m_renderer.setEraser(eraserMode());
    m_renderer.setSettings(settings);
    m_renderer.setAlphaLocked(layer->alphaLocked());

    // El renderer pinta sobre el buffer de la capa; las coordenadas de
    // documento son las coordenadas de píxel del buffer.
    m_renderer.setSymmetry(canvas->symmetry());

    m_renderer.begin(layer->image());
    m_renderer.strokeSegment(event.lastPos, event.pos, event.pressure, event.pressure);
    canvas->update();
    m_lastPressure = event.pressure;
    m_active = true;
}

void BrushTool::beginStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    canvas->document()->pushUndo();
    startRenderer(canvas, event);
}

void BrushTool::continueStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (!m_active)
        return;
    m_renderer.strokeSegment(event.lastPos, event.pos, m_lastPressure, event.pressure);
    m_lastPressure = event.pressure;
    canvas->update();
}

void BrushTool::endStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    if (!m_active)
        return;
    m_renderer.strokeSegment(event.lastPos, event.pos, m_lastPressure, event.pressure);
    m_renderer.end();
    m_active = false;
    canvas->update();
}

} // namespace nsp
