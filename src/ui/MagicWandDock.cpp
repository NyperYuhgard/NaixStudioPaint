#include "ui/MagicWandDock.h"

#include "tools/MagicWandTool.h"

#include <QGroupBox>
#include <QLabel>
#include <QRadioButton>
#include <QSlider>
#include <QVBoxLayout>

namespace nsp {

MagicWandDock::MagicWandDock(QWidget *parent)
    : QDockWidget(parent)
{
    setWindowTitle(QStringLiteral("Varita mágica"));
    setObjectName(QStringLiteral("magicWandDock"));

    auto *container = new QWidget(this);
    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(10);

    // --- Grupo: Modo ---
    auto *modeGroup = new QGroupBox(QStringLiteral("Modo"), container);
    auto *modeLayout = new QVBoxLayout(modeGroup);
    modeLayout->setSpacing(4);

    m_contiguousRadio = new QRadioButton(QStringLiteral("Contiguo"), modeGroup);
    m_contiguousRadio->setToolTip(QStringLiteral("Flood fill desde el punto pulsado"));
    m_allSimilarRadio = new QRadioButton(QStringLiteral("Todo similar"), modeGroup);
    m_allSimilarRadio->setToolTip(QStringLiteral("Todos los píxeles del mismo color en toda la imagen"));
    m_emptySpaceRadio = new QRadioButton(QStringLiteral("Espacio vacío"), modeGroup);
    m_emptySpaceRadio->setToolTip(QStringLiteral("Selecciona todos los píxeles transparentes"));

    modeLayout->addWidget(m_contiguousRadio);
    modeLayout->addWidget(m_allSimilarRadio);
    modeLayout->addWidget(m_emptySpaceRadio);
    layout->addWidget(modeGroup);

    // --- Grupo: Tolerancia ---
    auto *tolGroup = new QGroupBox(QStringLiteral("Tolerancia"), container);
    auto *tolLayout = new QVBoxLayout(tolGroup);
    tolLayout->setSpacing(4);

    auto *tolSliderRow = new QHBoxLayout;
    m_toleranceSlider = new QSlider(Qt::Horizontal);
    m_toleranceSlider->setRange(0, 255);
    m_toleranceSlider->setValue(30);
    tolSliderRow->addWidget(m_toleranceSlider);
    m_toleranceLabel = new QLabel(QStringLiteral("30"));
    m_toleranceLabel->setFixedWidth(28);
    tolSliderRow->addWidget(m_toleranceLabel);
    tolLayout->addLayout(tolSliderRow);
    layout->addWidget(tolGroup);

    // --- Grupo: Muestrear ---
    auto *sampleGroup = new QGroupBox(QStringLiteral("Muestrear"), container);
    auto *sampleLayout = new QVBoxLayout(sampleGroup);
    sampleLayout->setSpacing(4);

    m_compositeRadio = new QRadioButton(QStringLiteral("Composición"), sampleGroup);
    m_compositeRadio->setToolTip(QStringLiteral("Capas visibles compuestas"));
    m_activeLayerRadio = new QRadioButton(QStringLiteral("Capa activa"), sampleGroup);
    m_activeLayerRadio->setToolTip(QStringLiteral("Solo la capa seleccionada"));

    sampleLayout->addWidget(m_compositeRadio);
    sampleLayout->addWidget(m_activeLayerRadio);
    layout->addWidget(sampleGroup);

    layout->addStretch(1);
    setWidget(container);

    connect(m_contiguousRadio, &QRadioButton::toggled, this, &MagicWandDock::onModeChanged);
    connect(m_allSimilarRadio, &QRadioButton::toggled, this, &MagicWandDock::onModeChanged);
    connect(m_emptySpaceRadio, &QRadioButton::toggled, this, &MagicWandDock::onModeChanged);
    connect(m_toleranceSlider, &QSlider::valueChanged, this, &MagicWandDock::onToleranceChanged);
    connect(m_compositeRadio, &QRadioButton::toggled, this, &MagicWandDock::onSampleChanged);
    connect(m_activeLayerRadio, &QRadioButton::toggled, this, &MagicWandDock::onSampleChanged);

    // Valores por defecto (sin tool).
    m_contiguousRadio->setChecked(true);
    m_compositeRadio->setChecked(true);
}

void MagicWandDock::setTool(MagicWandTool *tool)
{
    m_tool = tool;
    syncFromTool();
}

void MagicWandDock::syncFromTool()
{
    if (!m_tool)
        return;
    m_updating = true;

    switch (m_tool->mode()) {
    case WandMode::Contiguous:
        m_contiguousRadio->setChecked(true);
        break;
    case WandMode::AllSimilar:
        m_allSimilarRadio->setChecked(true);
        break;
    case WandMode::EmptySpace:
        m_emptySpaceRadio->setChecked(true);
        break;
    }

    m_toleranceSlider->setValue(m_tool->tolerance());
    m_toleranceLabel->setText(QString::number(m_tool->tolerance()));

    switch (m_tool->sample()) {
    case WandSample::Composite:
        m_compositeRadio->setChecked(true);
        break;
    case WandSample::ActiveLayer:
        m_activeLayerRadio->setChecked(true);
        break;
    }

    m_updating = false;
}

void MagicWandDock::onModeChanged()
{
    if (!m_tool || m_updating)
        return;
    if (m_contiguousRadio->isChecked())
        m_tool->setMode(WandMode::Contiguous);
    else if (m_allSimilarRadio->isChecked())
        m_tool->setMode(WandMode::AllSimilar);
    else if (m_emptySpaceRadio->isChecked())
        m_tool->setMode(WandMode::EmptySpace);
}

void MagicWandDock::onToleranceChanged(int value)
{
    if (!m_tool || m_updating)
        return;
    m_tool->setTolerance(value);
    m_toleranceLabel->setText(QString::number(value));
}

void MagicWandDock::onSampleChanged()
{
    if (!m_tool || m_updating)
        return;
    if (m_compositeRadio->isChecked())
        m_tool->setSample(WandSample::Composite);
    else if (m_activeLayerRadio->isChecked())
        m_tool->setSample(WandSample::ActiveLayer);
}

} // namespace nsp
