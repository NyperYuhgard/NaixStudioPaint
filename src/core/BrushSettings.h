#pragma once

#include <QColor>

namespace nsp {

class BrushSettings {
public:
    BrushSettings() = default;

    qreal size() const { return m_size; }
    void setSize(qreal size) { m_size = qBound<qreal>(1.0, size, 1000.0); }

    qreal opacity() const { return m_opacity; }
    void setOpacity(qreal opacity) { m_opacity = qBound<qreal>(0.0, opacity, 1.0); }

    qreal hardness() const { return m_hardness; }
    void setHardness(qreal hardness) { m_hardness = qBound<qreal>(0.0, hardness, 1.0); }

    qreal spacing() const { return m_spacing; }
    void setSpacing(qreal spacing) { m_spacing = qBound<qreal>(0.0, spacing, 1.0); }

    bool usePressureSize() const { return m_usePressureSize; }
    void setUsePressureSize(bool use) { m_usePressureSize = use; }

    qreal flow() const { return m_flow; }
    void setFlow(qreal flow) { m_flow = qBound<qreal>(0.0, flow, 1.0); }

    QColor color() const { return m_color; }
    void setColor(const QColor &color) { m_color = color; }

    QColor secondaryColor() const { return m_secondaryColor; }
    void setSecondaryColor(const QColor &color) { m_secondaryColor = color; }

private:
    qreal m_size = 8.0;
    qreal m_opacity = 1.0;
    qreal m_hardness = 0.8;
    qreal m_spacing = 0.15;
    qreal m_flow = 1.0;
    bool m_usePressureSize = true;
    QColor m_color = QColor(20, 20, 25);
    QColor m_secondaryColor = QColor(255, 255, 255);
};

} // namespace nsp
