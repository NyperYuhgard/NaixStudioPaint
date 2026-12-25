#pragma once

#include "core/BrushSettings.h"
#include "tools/Tool.h"

#include <QHash>
#include <QObject>
#include <QVector>

namespace nsp {

class CanvasWidget;

class ToolManager : public QObject {
    Q_OBJECT
public:
    explicit ToolManager(QObject *parent = nullptr);
    ~ToolManager() override;

    enum class ToolId {
        Brush,
        Eraser,
        Fill,
        Select,
        Eyedropper,
        Hand,
        Zoom,
        Gradient,
        MagicWand,
        Smudge,
        Lasso,
        Liquify,
        Pen,
        CloneStamp,
        Move,
        Text
    };

    void registerTool(ToolId id, Tool *tool);

    Tool *currentTool() { return m_toolMap.value(m_currentId, nullptr); }
    const Tool *currentTool() const { return m_toolMap.value(m_currentId, nullptr); }
    ToolId currentToolId() const { return m_currentId; }

    void setCurrentTool(ToolId id);
    void setCurrentToolByName(const QString &name);

    BrushSettings &brushSettings() { return m_brushSettings; }
    const BrushSettings &brushSettings() const { return m_brushSettings; }

    /// Aplica el color al pincel y notifica a la UI (p. ej. el ColorDock).
    void setBrushColor(const QColor &color);

signals:
    void brushColorChanged(const QColor &color);
    /// La herramienta activa ha cambiado (para confirmar selecciones flotantes).
    void toolChanged();

public:
    /// true cuando la herramienta debe mostrar el cursor de pincel.
    bool showCursor() const {
        return m_currentId == ToolId::Brush || m_currentId == ToolId::Eraser
               || m_currentId == ToolId::Smudge || m_currentId == ToolId::Liquify
               || m_currentId == ToolId::CloneStamp;
    }

    Qt::CursorShape currentCursor() const;

    bool isStrokeActive() const { return m_strokeActive; }
    void setStrokeActive(bool active) { m_strokeActive = active; }

    void beginStroke(CanvasWidget *canvas, const ToolEvent &event);
    void continueStroke(CanvasWidget *canvas, const ToolEvent &event);
    void endStroke(CanvasWidget *canvas, const ToolEvent &event);

private:
    QHash<ToolId, Tool *> m_toolMap; ///< Dueño de las herramientas registradas.
    ToolId m_currentId = ToolId::Brush;
    BrushSettings m_brushSettings;
    bool m_strokeActive = false;
};

} // namespace nsp
