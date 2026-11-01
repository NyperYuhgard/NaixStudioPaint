#pragma once

#include "tools/Tool.h"

namespace nsp {

/// Modo de selección de la varita mágica.
enum class WandMode {
    Contiguous,   ///< Flood fill contiguo desde el punto pulsado.
    AllSimilar,   ///< Selecciona todos los píxeles de color similar en toda la imagen.
    EmptySpace    ///< Selecciona todos los píxeles transparentes (espacio en blanco).
};

/// Fuente de muestreo de la varita mágica.
enum class WandSample {
    Composite,    ///< Muestrea de la composición (capas visibles).
    ActiveLayer   ///< Muestrea solo de la capa activa.
};

/// Varita mágica: selecciona región de color similar al punto pulsado.
/// Modificadores: Shift suma a la selección, Alt resta.
class MagicWandTool : public Tool {
public:
    MagicWandTool() = default;

    QString name() const override { return QStringLiteral("Varita mágica"); }
    Qt::CursorShape cursor() const override { return Qt::PointingHandCursor; }
    bool requiresUnlockedLayer() const override { return false; }

    void beginStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void continueStroke(CanvasWidget *canvas, const ToolEvent &event) override;
    void endStroke(CanvasWidget *canvas, const ToolEvent &event) override;

    WandMode mode() const { return m_mode; }
    void setMode(WandMode mode) { m_mode = mode; }

    WandSample sample() const { return m_sample; }
    void setSample(WandSample sample) { m_sample = sample; }

    int tolerance() const { return m_tolerance; }
    void setTolerance(int tolerance) { m_tolerance = qBound(0, tolerance, 255); }

private:
    WandMode m_mode = WandMode::Contiguous;
    WandSample m_sample = WandSample::Composite;
    int m_tolerance = 30;
};

} // namespace nsp
