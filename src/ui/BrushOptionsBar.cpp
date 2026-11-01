#include "ui/BrushOptionsBar.h"

#include "tools/ToolManager.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QSlider>

namespace nsp {

BrushOptionsBar::BrushOptionsBar(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(8, 4, 8, 4);
    layout->setSpacing(8);

    auto addSlider = [&layout](const QString &labelText, QSlider *&slider,
                               QLabel *&valueLabel, int min, int max, int init) {
        auto *label = new QLabel(labelText);
        layout->addWidget(label);
        slider = new QSlider(Qt::Horizontal);
        slider->setRange(min, max);
        slider->setValue(init);
        slider->setMinimumWidth(160);
        slider->setToolTip(labelText);
        layout->addWidget(slider);
        valueLabel = new QLabel(QString::number(init));
        valueLabel->setFixedWidth(30);
        layout->addWidget(valueLabel);
    };

    addSlider(QStringLiteral("Tamaño"), m_sizeSlider, m_sizeLabel, 1, 200, 8);
    addSlider(QStringLiteral("Opacidad"), m_opacitySlider, m_opacityLabel, 1, 100, 100);
    addSlider(QStringLiteral("Dureza"), m_hardnessSlider, m_hardnessLabel, 0, 100, 80);
    addSlider(QStringLiteral("Espaciado"), m_spacingSlider, m_spacingLabel, 1, 100, 15);

    layout->addStretch(1);

    connect(m_sizeSlider, &QSlider::valueChanged, this, &BrushOptionsBar::onSizeChanged);
    connect(m_opacitySlider, &QSlider::valueChanged, this, &BrushOptionsBar::onOpacityChanged);
    connect(m_hardnessSlider, &QSlider::valueChanged, this, &BrushOptionsBar::onHardnessChanged);
    connect(m_spacingSlider, &QSlider::valueChanged, this, &BrushOptionsBar::onSpacingChanged);
}

void BrushOptionsBar::setToolManager(ToolManager *manager)
{
    m_toolManager = manager;
    syncFromToolManager();
}

void BrushOptionsBar::syncFromToolManager()
{
    if (!m_toolManager)
        return;
    m_updating = true;
    const BrushSettings &bs = m_toolManager->brushSettings();
    m_sizeSlider->setValue(qRound(bs.size()));
    m_opacitySlider->setValue(qRound(bs.opacity() * 100));
    m_hardnessSlider->setValue(qRound(bs.hardness() * 100));
    m_spacingSlider->setValue(qRound(bs.spacing() * 100));
    m_updating = false;
}

void BrushOptionsBar::onSizeChanged(int value)
{
    if (!m_toolManager || m_updating)
        return;
    m_toolManager->brushSettings().setSize(value);
    m_sizeLabel->setText(QString::number(value));
}

void BrushOptionsBar::onOpacityChanged(int value)
{
    if (!m_toolManager || m_updating)
        return;
    m_toolManager->brushSettings().setOpacity(value / 100.0);
    m_opacityLabel->setText(QString::number(value));
}

void BrushOptionsBar::onHardnessChanged(int value)
{
    if (!m_toolManager || m_updating)
        return;
    m_toolManager->brushSettings().setHardness(value / 100.0);
    m_hardnessLabel->setText(QString::number(value));
}

void BrushOptionsBar::onSpacingChanged(int value)
{
    if (!m_toolManager || m_updating)
        return;
    m_toolManager->brushSettings().setSpacing(value / 100.0);
    m_spacingLabel->setText(QString::number(value));
}

} // namespace nsp
