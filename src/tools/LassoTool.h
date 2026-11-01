#pragma once

#include "tools/SelectTool.h"
#include "tools/Tool.h"

#include <QPolygonF>

namespace nsp {

/// Lazo: arrastre para una selección a mano alzada, o clic a clic para una
/// poligonal (Enter cierra, Esc cancela). Shift suma, Alt resta. La selección
/// se recorta a los límites del lienzo. Con una selección ya hecha, arrastrar
/// sobre ella la mueve/escala/deforma igual que la herramienta Selección.
class LassoTool : public Tool {
public:
    LassoTool() = default;

    QString name() const override { return QStringLiteral("Lazo"); }
    Qt::CursorShape cursor() const override { return Qt::CrossCursor; }
    bool requiresUnlockedLayer() const override { return false; }

    void beginStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void continueStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void endStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void drawOverlay(QPainter *painter, const CanvasWidget *canvas) const override;
    bool keyCommand(CanvasWidget *canvas, int key, Qt::KeyboardModifiers modifiers) override;

private:
    void commit(CanvasWidget *canvas);

    QPolygonF m_points;   ///< vértices actuales (al menos 1)
    bool m_active = false;
    bool m_dragging = false;
    bool m_lastWasClick = false;
    QPointF m_lastPos;
    Qt::KeyboardModifiers m_modifiers = Qt::NoModifier;

    SelectTool m_manip;        ///< manipulación del contenido ya seleccionado
    bool m_manipActive = false;
};

} // namespace nsp
