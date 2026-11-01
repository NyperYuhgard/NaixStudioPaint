#include "tools/ToolManager.h"

namespace nsp {

ToolManager::ToolManager(QObject *parent)
    : QObject(parent)
{
}

ToolManager::~ToolManager()
{
    qDeleteAll(m_toolMap);
}

void ToolManager::setBrushColor(const QColor &color)
{
    if (m_brushSettings.color() == color)
        return;
    m_brushSettings.setColor(color);
    emit brushColorChanged(color);
}

void ToolManager::registerTool(ToolId id, Tool *tool)
{
    m_toolMap.insert(id, tool);
}

void ToolManager::setCurrentTool(ToolId id)
{
    if (m_toolMap.contains(id) && m_currentId != id) {
        m_currentId = id;
        emit toolChanged();
    }
}

void ToolManager::setCurrentToolByName(const QString &name)
{
    for (auto it = m_toolMap.constBegin(); it != m_toolMap.constEnd(); ++it) {
        if (it.value() && it.value()->name() == name) {
            if (m_currentId != it.key()) {
                m_currentId = it.key();
                emit toolChanged();
            }
            return;
        }
    }
}

Qt::CursorShape ToolManager::currentCursor() const
{
    const Tool *tool = currentTool();
    if (tool)
        return tool->cursor();
    return Qt::CrossCursor;
}

void ToolManager::beginStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    m_strokeActive = true;
    Tool *tool = currentTool();
    if (tool)
        tool->beginStroke(canvas, event);
}

void ToolManager::continueStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    Tool *tool = currentTool();
    if (tool)
        tool->continueStroke(canvas, event);
}

void ToolManager::endStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    Tool *tool = currentTool();
    if (tool)
        tool->endStroke(canvas, event);
    m_strokeActive = false;
}

} // namespace nsp
