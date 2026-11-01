#pragma once

#include "tools/Tool.h"

#include <QPointF>
#include <QPolygonF>
#include <QTransform>

namespace nsp {

/// Selección con manipulación de contenido:
///  - Arrastrar fuera / sin selección: dibuja un marco (selección).
///  - Arrastrar dentro: mueve el contenido seleccionado.
///  - Arrastrar un borde: redimensiona el contenido en un eje.
///  - Arrastrar una esquina: deforma el contenido (transformación libre).
///
/// Al empezar a manipular, el contenido se corta de la capa y queda flotando
/// (capa temporal) sin volver a tocar la capa hasta confirmar con Enter o
/// haciendo clic fuera de la selección; así el contenido subyacente nunca se
/// destruye mientras se recoloca el seleccionado.
class SelectTool : public Tool {
public:
    SelectTool() = default;

    QString name() const override { return QStringLiteral("Selección"); }
    Qt::CursorShape cursor() const override { return Qt::CrossCursor; }

    void beginStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void continueStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void endStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    bool keyCommand(CanvasWidget *canvas, int key, Qt::KeyboardModifiers modifiers) override;

    /// Si hay selección y el clic cae sobre ella (interior, borde o esquina),
    /// corta el contenido (si aún no flota) y empieza la manipulación,
    /// devolviendo true. En caso contrario no toca nada y devuelve false.
    /// Permite que otras herramientas (Lazo) deleguen la transformación.
    bool tryBeginManipulation(CanvasWidget *canvas, const ToolEvent &event);

private:
    enum class Mode {
        Idle,
        Marquee,
        Move,     ///< arrastrar dentro: mover contenido
        Scale,    ///< arrastrar borde: redimensionar un eje
        Deform    ///< arrastrar esquina: transformación libre
    };

    /// 0..3 esquinas (TL,TR,BR,BL), 4..7 bordes (T,R,B,L), 8 = interior.
    int hitTest(const CanvasWidget *canvas, const QPointF &docPos) const;

    /// Actualiza la colocación del flotante y la selección que la refleja.
    void updatePlacement(CanvasWidget *canvas);

    Mode m_mode = Mode::Idle;
    QPointF m_anchor;        ///< origen del marco o del arrastre
    QPointF m_lastPos;
    int m_activeHandle = -1;
    bool m_proportionalScale = false;

    QPolygonF m_origQuad;    ///< cuadrilátero de origen del flotante (doc coords)
    QPolygonF m_quad;        ///< esquinas actuales del flotante (doc coords)
};

} // namespace nsp
