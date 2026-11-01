#include "ui/NewDocumentDialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace nsp {

namespace {

struct Preset {
    const char *label;
    int width;
    int height;
};

const Preset kPresets[] = {
    {"A4 150 dpi", 1240, 1754},
    {"A4 300 dpi", 2480, 3508},
    {"A3 300 dpi", 3508, 4961},
    {"1920 x 1080", 1920, 1080},
    {"2560 x 1440", 2560, 1440},
    {"3840 x 2160", 3840, 2160},
    {"1000 x 1000", 1000, 1000},
    {"2000 x 2000", 2000, 2000},
    {"4096 x 4096", 4096, 4096},
    {"Personalizado", 1920, 1080},
};

ResizeAnchor anchorFromIndex(int index)
{
    return ResizeAnchor(index);
}

} // namespace

bool NewDocumentDialog::getNewDocument(QWidget *parent, QString &name, int &width, int &height)
{
    NewDocumentDialog dialog(parent, false, 1920, 1080);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    name = dialog.m_nameEdit->text();
    width = dialog.m_widthSpin->value();
    height = dialog.m_heightSpin->value();
    return true;
}

bool NewDocumentDialog::getResizeCanvas(QWidget *parent, int &width, int &height,
                                        ResizeAnchor &anchor)
{
    NewDocumentDialog dialog(parent, true, width, height);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    width = dialog.m_widthSpin->value();
    height = dialog.m_heightSpin->value();
    anchor = anchorFromIndex(dialog.m_anchorCombo->currentIndex());
    return true;
}

NewDocumentDialog::NewDocumentDialog(QWidget *parent, bool resizeMode, int initialWidth,
                                     int initialHeight)
    : QDialog(parent)
    , m_resizeMode(resizeMode)
{
    setWindowTitle(m_resizeMode ? QStringLiteral("Cambiar tamaño del lienzo")
                                : QStringLiteral("Nuevo documento"));
    setMinimumWidth(380);

    auto *layout = new QVBoxLayout(this);

    if (!m_resizeMode) {
        m_nameEdit = new QLineEdit(QStringLiteral("Sin título"), this);
        layout->addWidget(new QLabel(QStringLiteral("Nombre:"), this));
        layout->addWidget(m_nameEdit);
    }

    auto *form = new QFormLayout;
    m_widthSpin = new QSpinBox(this);
    m_widthSpin->setRange(1, 32768);
    m_widthSpin->setValue(initialWidth);
    m_heightSpin = new QSpinBox(this);
    m_heightSpin->setRange(1, 32768);
    m_heightSpin->setValue(initialHeight);
    form->addRow(QStringLiteral("Ancho (px):"), m_widthSpin);
    form->addRow(QStringLiteral("Alto (px):"), m_heightSpin);
    layout->addLayout(form);

    m_presetCombo = new QComboBox(this);
    for (const Preset &preset : kPresets)
        m_presetCombo->addItem(QString::fromLatin1(preset.label));
    m_presetCombo->setCurrentIndex(-1);
    connect(m_presetCombo, qOverload<int>(&QComboBox::activated), this,
            &NewDocumentDialog::applyPreset);
    layout->addWidget(new QLabel(QStringLiteral("Predefinido:"), this));
    layout->addWidget(m_presetCombo);

    if (m_resizeMode) {
        m_anchorCombo = new QComboBox(this);
        m_anchorCombo->addItem(QStringLiteral("Superior izquierda"));
        m_anchorCombo->addItem(QStringLiteral("Superior centro"));
        m_anchorCombo->addItem(QStringLiteral("Superior derecha"));
        m_anchorCombo->addItem(QStringLiteral("Centro izquierda"));
        m_anchorCombo->addItem(QStringLiteral("Centro"));
        m_anchorCombo->addItem(QStringLiteral("Centro derecha"));
        m_anchorCombo->addItem(QStringLiteral("Inferior izquierda"));
        m_anchorCombo->addItem(QStringLiteral("Inferior centro"));
        m_anchorCombo->addItem(QStringLiteral("Inferior derecha"));
        m_anchorCombo->setCurrentIndex(int(ResizeAnchor::Center));
        form->addRow(QStringLiteral("Anclar contenido a:"), m_anchorCombo);
    }

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(
        m_resizeMode ? QStringLiteral("Redimensionar") : QStringLiteral("Crear"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

void NewDocumentDialog::applyPreset(int index)
{
    if (index < 0 || index >= int(sizeof(kPresets) / sizeof(kPresets[0])))
        return;
    const Preset &preset = kPresets[index];
    m_widthSpin->setValue(preset.width);
    m_heightSpin->setValue(preset.height);
}

} // namespace nsp
