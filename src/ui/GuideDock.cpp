#include "ui/GuideDock.h"

#include "canvas/CanvasWidget.h"
#include "core/Document.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>

namespace nsp {

GuideDock::GuideDock(QWidget *parent)
    : QDockWidget(parent)
{
    setWindowTitle(QStringLiteral("Asistencia"));
    setObjectName(QStringLiteral("guideDock"));

    auto *container = new QWidget(this);
    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(6);

    // --- Estabilizador ---
    auto *stabilizerBox = new QGroupBox(QStringLiteral("Estabilizador"), this);
    auto *stabLayout = new QVBoxLayout(stabilizerBox);
    m_stabilizerSlider = new QSlider(Qt::Horizontal, stabilizerBox);
    m_stabilizerSlider->setRange(0, 100);
    m_stabilizerSlider->setValue(0);
    m_stabilizerSlider->setToolTip(QStringLiteral("Suavizado del trazo (0 = sin estabilizar)"));
    stabLayout->addWidget(m_stabilizerSlider);
    layout->addWidget(stabilizerBox);

    // --- Simetría ---
    auto *symBox = new QGroupBox(QStringLiteral("Simetría"), this);
    auto *symLayout = new QFormLayout(symBox);
    m_mirrorH = new QCheckBox(QStringLiteral("Espejo horizontal"), symBox);
    m_mirrorV = new QCheckBox(QStringLiteral("Espejo vertical"), symBox);
    symLayout->addRow(m_mirrorH);
    symLayout->addRow(m_mirrorV);
    auto *radialRow = new QHBoxLayout();
    m_radialSpin = new QSpinBox(symBox);
    m_radialSpin->setRange(0, 16);
    m_radialSpin->setValue(0);
    m_radialSpin->setSpecialValueText(QStringLiteral("Off"));
    radialRow->addWidget(new QLabel(QStringLiteral("Radial (n):"), symBox));
    radialRow->addWidget(m_radialSpin);
    symLayout->addRow(radialRow);
    auto *centerReset = new QPushButton(QStringLiteral("Centrar simetría"), symBox);
    symLayout->addRow(centerReset);
    layout->addWidget(symBox);

    // --- Perspectiva ---
    auto *perspBox = new QGroupBox(QStringLiteral("Perspectiva"), this);
    auto *perspLayout = new QFormLayout(perspBox);
    m_perspectiveCombo = new QComboBox(perspBox);
    m_perspectiveCombo->addItem(QStringLiteral("Desactivada"));
    m_perspectiveCombo->addItem(QStringLiteral("1 punto"));
    m_perspectiveCombo->addItem(QStringLiteral("2 puntos"));
    m_perspectiveCombo->addItem(QStringLiteral("3 puntos"));
    perspLayout->addRow(QStringLiteral("Guías"), m_perspectiveCombo);

    m_snapSlider = new QSlider(Qt::Horizontal, perspBox);
    m_snapSlider->setRange(0, 100);
    m_snapSlider->setValue(12);
    m_snapSlider->setToolTip(QStringLiteral("Tolerancia de ajuste del trazo a las guías"));
    perspLayout->addRow(QStringLiteral("Snap"), m_snapSlider);
    layout->addWidget(perspBox);

    layout->addStretch(1);
    setWidget(container);

    connect(m_stabilizerSlider, &QSlider::valueChanged, this, &GuideDock::onStabilizerChanged);
    connect(m_mirrorH, &QCheckBox::toggled, this, &GuideDock::onMirrorH);
    connect(m_mirrorV, &QCheckBox::toggled, this, &GuideDock::onMirrorV);
    connect(m_radialSpin, QOverload<int>::of(&QSpinBox::valueChanged), this,
            &GuideDock::onRadialChanged);
    connect(m_perspectiveCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &GuideDock::onPerspectiveModeChanged);
    connect(m_snapSlider, &QSlider::valueChanged, this, &GuideDock::onSnapToleranceChanged);
    connect(centerReset, &QPushButton::clicked, this, &GuideDock::onCenterReset);
}

void GuideDock::setCanvas(CanvasWidget *canvas)
{
    m_canvas = canvas;
}

void GuideDock::onStabilizerChanged(int value)
{
    if (m_canvas)
        m_canvas->setStabilizerStrength(value);
}

void GuideDock::onMirrorH(bool checked)
{
    if (m_canvas)
        m_canvas->symmetry().mirrorH = checked;
    if (m_canvas)
        m_canvas->update();
}

void GuideDock::onMirrorV(bool checked)
{
    if (m_canvas)
        m_canvas->symmetry().mirrorV = checked;
    if (m_canvas)
        m_canvas->update();
}

void GuideDock::onRadialChanged(int value)
{
    if (m_canvas)
        m_canvas->symmetry().radialSegments = value;
    if (m_canvas)
        m_canvas->update();
}

void GuideDock::onPerspectiveModeChanged(int index)
{
    if (!m_canvas)
        return;
    PerspectiveGuide::Mode mode = PerspectiveGuide::Mode::None;
    switch (index) {
    case 1: mode = PerspectiveGuide::Mode::OnePoint; break;
    case 2: mode = PerspectiveGuide::Mode::TwoPoint; break;
    case 3: mode = PerspectiveGuide::Mode::ThreePoint; break;
    default: break;
    }
    m_canvas->perspective().setMode(mode);
    if (m_canvas->document()) {
        // Inicializar puntos de fuga respecto a la página.
        const QRectF cr = m_canvas->document()->canvasRect();
        const qreal midY = m_canvas->perspective().horizonY();
        if (mode == PerspectiveGuide::Mode::OnePoint) {
            m_canvas->perspective().vanishingPoints()[0] = cr.center();
        } else if (mode == PerspectiveGuide::Mode::TwoPoint) {
            m_canvas->perspective().vanishingPoints()[0] = QPointF(cr.left(), midY);
            m_canvas->perspective().vanishingPoints()[1] = QPointF(cr.right(), midY);
        } else if (mode == PerspectiveGuide::Mode::ThreePoint) {
            m_canvas->perspective().vanishingPoints()[0] = QPointF(cr.left(), midY);
            m_canvas->perspective().vanishingPoints()[1] = QPointF(cr.right(), midY);
            m_canvas->perspective().vanishingPoints()[2] = QPointF(cr.center().x(), midY - cr.height() * 2.0);
        }
        m_canvas->perspective().setHorizonY(cr.center().y());
    }
    m_canvas->update();
}

void GuideDock::onSnapToleranceChanged(int value)
{
    if (m_canvas)
        m_canvas->setSnapTolerance(value);
}

void GuideDock::onCenterReset()
{
    if (!m_canvas || !m_canvas->document())
        return;
    m_canvas->symmetry().center = m_canvas->document()->canvasRect().center();
    m_canvas->update();
}

} // namespace nsp
