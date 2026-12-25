#include "ui/PreferencesDialog.h"

#include "io/VideoExporter.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>
#include "ui/Icons.h"

namespace nsp {

namespace {
const QString kBackendKey = QStringLiteral("render/backend");
const QString kGpuModeKey = QStringLiteral("render/gpu_mode");
const QString kThemeKey = QStringLiteral("ui/theme");
const QString kRadialPrefix = QStringLiteral("radial/slot_");
const QString kAnimFpsKey = QStringLiteral("anim/fps");
const QString kOnionKey = QStringLiteral("anim/onion");
const QString kOnionRadioKey = QStringLiteral("anim/onionRadio");

struct ToolInfo {
    const char *name;
    const char *label;
};

const ToolInfo kTools[] = {
    { "Pincel",       "Pincel (B)" },
    { "Goma",         "Goma (E)" },
    { "Relleno",      "Relleno (G)" },
    { "Selección",    "Selección (M)" },
    { "Varita",       "Varita mágica (W)" },
    { "Lazo",         "Lazo (L)" },
    { "Cuentagotas",  "Cuentagotas (I)" },
    { "Degradado",    "Degradado (U)" },
    { "Dedo",         "Dedo (S)" },
    { "Liquify",      "Liquify (K)" },
    { "Pluma",        "Pluma (P)" },
    { "Clonar",       "Clonar (C)" },
    { "Mover",        "Mover (V)" },
    { "Texto",        "Texto (T)" },
    { "Mano",         "Mano (H)" },
    { "Zoom",         "Zoom (Z)" },
};
constexpr int kToolCount = sizeof(kTools) / sizeof(kTools[0]);

// Valores por defecto de los 6 slots: las herramientas más usadas.
const char *kDefaults[] = { "Pincel", "Goma", "Relleno", "Selección", "Cuentagotas", "Mover" };

void populateToolCombo(QComboBox *combo)
{
    combo->addItem(QStringLiteral("(vacío)"), QString());
    for (int i = 0; i < kToolCount; ++i)
        combo->addItem(QString::fromLatin1(kTools[i].label),
                       QString::fromLatin1(kTools[i].name));
}

int findToolIndex(QComboBox *combo, const QString &toolName)
{
    if (toolName.isEmpty())
        return 0;
    for (int i = 1; i < combo->count(); ++i) {
        if (combo->itemData(i).toString() == toolName)
            return i;
    }
    return 0;
}
} // namespace

PreferencesDialog::PreferencesDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Preferencias"));
    setModal(true);
    setMinimumWidth(380);

    auto *layout = new QVBoxLayout(this);

    auto *form = new QFormLayout;
    m_backendCombo = new QComboBox(this);
    m_backendCombo->addItem(QStringLiteral("CPU (ráster, compatible)"), QStringLiteral("cpu"));
    m_backendCombo->addItem(QStringLiteral("GPU (OpenGL)"), QStringLiteral("gpu"));
    form->addRow(QStringLiteral("Motor de renderizado"), m_backendCombo);

    m_glModeCombo = new QComboBox(this);
    m_glModeCombo->addItem(QStringLiteral("OpenGL nativo (GPU real)"), QStringLiteral("native"));
#if defined(Q_OS_LINUX) || defined(__linux__)
    // Solo Linux: en Windows este modo no se ofrece.
    m_glModeCombo->addItem(QStringLiteral("OpenGL forzado por software (emulado)"), QStringLiteral("software"));
#endif
    form->addRow(QStringLiteral("Modo OpenGL (GPU)"), m_glModeCombo);

    m_themeCombo = new QComboBox(this);
    m_themeCombo->addItem(QStringLiteral("Claro"), QStringLiteral("light"));
    m_themeCombo->addItem(QStringLiteral("Oscuro"), QStringLiteral("dark"));
    form->addRow(QStringLiteral("Tema"), m_themeCombo);
    layout->addLayout(form);

    // --- ffmpeg, para el MP4 ---
    // El binario no se empaqueta: se le dice dónde está o se busca en el PATH.
    auto *ffmpegLabel = new QLabel(QStringLiteral("ffmpeg (exportar vídeo MP4)"), this);
    ffmpegLabel->setStyleSheet(QStringLiteral("font-weight: bold; margin-top: 8px;"));
    layout->addWidget(ffmpegLabel);

    auto *ffmpegRow = new QHBoxLayout;
    m_ffmpegEdit = new QLineEdit(this);
    m_ffmpegEdit->setPlaceholderText(QStringLiteral("Vacío: se busca en el PATH"));
    auto *ffmpegBuscar = new QPushButton(QStringLiteral("Buscar…"), this);
    auto *ffmpegQuitar = new QPushButton(QStringLiteral("Quitar"), this);
    ffmpegRow->addWidget(m_ffmpegEdit);
    ffmpegRow->addWidget(ffmpegBuscar);
    ffmpegRow->addWidget(ffmpegQuitar);
    layout->addLayout(ffmpegRow);

    m_ffmpegHint = new QLabel(this);
    m_ffmpegHint->setWordWrap(true);
    m_ffmpegHint->setStyleSheet(QStringLiteral("color: #888; font-size: 11px;"));
    layout->addWidget(m_ffmpegHint);

    connect(ffmpegBuscar, &QPushButton::clicked, this, [this] {
        const QString ruta = QFileDialog::getOpenFileName(
            this, QStringLiteral("Dónde está ffmpeg"));
        if (ruta.isEmpty())
            return;
        m_ffmpegEdit->setText(ruta);
        VideoExporter::setConfiguredPath(ruta);
        updateFfmpegHint();
        emit ffmpegChanged();
    });
    connect(ffmpegQuitar, &QPushButton::clicked, this, [this] {
        m_ffmpegEdit->clear();
        VideoExporter::setConfiguredPath(QString());
        updateFfmpegHint();
        emit ffmpegChanged();
    });
    connect(m_ffmpegEdit, &QLineEdit::editingFinished, this, [this] {
        VideoExporter::setConfiguredPath(m_ffmpegEdit->text().trimmed());
        updateFfmpegHint();
        emit ffmpegChanged();
    });

    // --- Rueda radial: 6 slots configurables ---
    auto *radialLabel = new QLabel(QStringLiteral("Rueda radial (clic derecho)"), this);
    radialLabel->setStyleSheet(QStringLiteral("font-weight: bold; margin-top: 8px;"));
    layout->addWidget(radialLabel);

    auto *radialLayout = new QFormLayout;
    const char *slotNames[] = { "1", "2", "3", "4", "5", "6" };
    for (int i = 0; i < kRadialSlotCount; ++i) {
        m_radialSlots[i] = new QComboBox(this);
        populateToolCombo(m_radialSlots[i]);
        radialLayout->addRow(QStringLiteral("Espacio %1:").arg(slotNames[i]),
                             m_radialSlots[i]);
    }
    layout->addLayout(radialLayout);

    m_hintLabel = new QLabel(this);
    m_hintLabel->setWordWrap(true);
    m_hintLabel->setStyleSheet(QStringLiteral("color: #888; font-size: 11px;"));
    layout->addWidget(m_hintLabel);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    loadSettings();
    connect(m_backendCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &PreferencesDialog::onBackendChanged);
    connect(m_themeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &PreferencesDialog::onThemeChanged);
    // Persistir también backend/tema al cambiar (antes solo se guardaban los
    // slots de la rueda radial).
    connect(m_backendCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &PreferencesDialog::saveSettings);
    connect(m_glModeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &PreferencesDialog::onBackendChanged);
    connect(m_glModeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &PreferencesDialog::saveSettings);
    connect(m_themeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &PreferencesDialog::saveSettings);
    // Guardar al cambiar cualquier combo de la rueda.
    for (int i = 0; i < kRadialSlotCount; ++i) {
        connect(m_radialSlots[i], QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, &PreferencesDialog::saveSettings);
    }
    onBackendChanged(m_backendCombo->currentIndex());
    onThemeChanged(m_themeCombo->currentIndex());
}

QString PreferencesDialog::renderBackend()
{
    QSettings settings;
    return settings.value(kBackendKey, QStringLiteral("cpu")).toString();
}

QString PreferencesDialog::gpuOpenGLMode()
{
    QSettings settings;
    return settings.value(kGpuModeKey, QStringLiteral("native")).toString();
}

QString PreferencesDialog::theme()
{
    QSettings settings;
    return settings.value(kThemeKey, QStringLiteral("light")).toString();
}

QString PreferencesDialog::radialSlotTool(int slot)
{
    if (slot < 0 || slot >= kRadialSlotCount)
        return QString();
    QSettings settings;
    const QString def = QString::fromLatin1(kDefaults[slot]);
    return settings.value(kRadialPrefix + QString::number(slot), def).toString();
}

int PreferencesDialog::animationFps()
{
    QSettings settings;
    return settings.value(kAnimFpsKey, 12).toInt();
}

void PreferencesDialog::setAnimationFps(int fps)
{
    QSettings settings;
    settings.setValue(kAnimFpsKey, qBound(1, fps, 60));
}

bool PreferencesDialog::onionSkin()
{
    QSettings settings;
    return settings.value(kOnionKey, false).toBool();
}

void PreferencesDialog::setOnionSkin(bool on)
{
    QSettings settings;
    settings.setValue(kOnionKey, on);
}

int PreferencesDialog::onionRadius()
{
    QSettings settings;
    return settings.value(kOnionRadioKey, 1).toInt();
}

void PreferencesDialog::setOnionRadius(int radius)
{
    QSettings settings;
    settings.setValue(kOnionRadioKey, qBound(1, radius, 3));
}

void PreferencesDialog::loadSettings()
{
    QSettings settings;
    const QString backend = settings.value(kBackendKey, QStringLiteral("cpu")).toString();
    const int idx = m_backendCombo->findData(backend);
    m_backendCombo->setCurrentIndex(qMax(0, idx));

    const QString gpuMode = settings.value(kGpuModeKey, QStringLiteral("native")).toString();
    const int gidx = m_glModeCombo->findData(gpuMode);
    m_glModeCombo->setCurrentIndex(qMax(0, gidx));

    const QString theme = settings.value(kThemeKey, QStringLiteral("light")).toString();
    const int tidx = m_themeCombo->findData(theme);
    m_themeCombo->setCurrentIndex(qMax(0, tidx));

    for (int i = 0; i < kRadialSlotCount; ++i) {
        const QString def = QString::fromLatin1(kDefaults[i]);
        const QString tool = settings.value(kRadialPrefix + QString::number(i), def).toString();
        m_radialSlots[i]->setCurrentIndex(findToolIndex(m_radialSlots[i], tool));
    }

    m_ffmpegEdit->setText(VideoExporter::configuredPath());
    updateFfmpegHint();
}

void PreferencesDialog::updateFfmpegHint()
{
    const QString encontrado = VideoExporter::detect();
    if (encontrado.isEmpty()) {
        m_ffmpegHint->setText(QStringLiteral(
            "No se encuentra ffmpeg: sin él no se puede exportar a MP4. Se puede "
            "exportar la secuencia de PNG y meterla en un vídeo con otro programa."));
        return;
    }
    m_ffmpegHint->setText(QStringLiteral("Se usará %1.").arg(encontrado));
}

void PreferencesDialog::saveSettings()
{
    QSettings settings;
    settings.setValue(kBackendKey, m_backendCombo->currentData().toString());
    settings.setValue(kGpuModeKey, m_glModeCombo->currentData().toString());
    settings.setValue(kThemeKey, m_themeCombo->currentData().toString());
    for (int i = 0; i < kRadialSlotCount; ++i)
        settings.setValue(kRadialPrefix + QString::number(i),
                          m_radialSlots[i]->currentData().toString());
}

void PreferencesDialog::onBackendChanged(int index)
{
    const QString backend = m_backendCombo->itemData(index).toString();
    const bool gpu = (backend == QLatin1String("gpu"));
    m_glModeCombo->setEnabled(gpu);

    if (gpu) {
        const QString mode = m_glModeCombo->currentData().toString();
        if (mode == QLatin1String("software")) {
            m_hintLabel->setText(
                QStringLiteral("GPU + OpenGL forzado por software: usa un contexto OpenGL "
                               "emulado por software para el lienzo. Puede ser útil para pruebas, "
                               "pero suele ser más lento. Afecta al dibujo (canvas). "
                               "El cambio se aplica al reiniciar."));
        } else {
            m_hintLabel->setText(
                QStringLiteral("GPU + OpenGL nativo: usa OpenGL por hardware para el lienzo "
                               "de dibujo (QPainter sobre OpenGL), sin shaders avanzados. "
                               "Afecta al dibujo (canvas). El cambio se aplica al reiniciar."));
        }
    } else {
        m_hintLabel->setText(
            QStringLiteral("CPU (raster/software): motor original para el lienzo, máxima "
                           "compatibilidad y normalmente el más estable en equipos modestos. "
                           "Afecta al dibujo (canvas). El cambio se aplica al reiniciar."));
    }
}

void PreferencesDialog::onThemeChanged(int index)
{
    const QString theme = m_themeCombo->itemData(index).toString();
    Icons::setTheme(theme);
    emit themeChanged(theme);
}

} // namespace nsp
