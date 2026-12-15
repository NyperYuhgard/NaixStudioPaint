#pragma once

#include <QDialog>

class QComboBox;
class QLabel;
class QLineEdit;

namespace nsp {

/// Diálogo de preferencias. Backend de renderizado, tema y rueda radial.
/// Las preferencias se persisten con QSettings.
class PreferencesDialog : public QDialog {
    Q_OBJECT
public:
    explicit PreferencesDialog(QWidget *parent = nullptr);

    /// Backend seleccionado: "cpu" | "gpu".
    static QString renderBackend();
    /// Modo OpenGL cuando backend=gpu: "native" | "software".
    static QString gpuOpenGLMode();

    /// Tema activo: "light" | "dark".
    static QString theme();

    /// Herramienta configurada para un slot de la rueda radial (0-5).
    /// Devuelve el nombre de la herramienta o vacío si el slot está vacío.
    static QString radialSlotTool(int slot);

    /// Velocidad de la reproducción, en fotogramas por segundo. Lo lee y lo
    /// escribe la línea de tiempo: el diálogo no enseña este valor.
    static int animationFps();
    static void setAnimationFps(int fps);

    /// Cebolla: si está puesta y cuántos fotogramas por lado. Tampoco los
    /// enseña el diálogo; los usa la línea de tiempo.
    static bool onionSkin();
    static void setOnionSkin(bool on);
    static int onionRadius();
    static void setOnionRadius(int radius);

    /// Total de slots de la rueda radial.
    static constexpr int kRadialSlotCount = 6;

signals:
    void themeChanged(const QString &theme);
    /// Se pulsa o se borra la ruta de ffmpeg: la ventana vuelve a mirar si está.
    void ffmpegChanged();

private slots:
    void onBackendChanged(int index);
    void onThemeChanged(int index);

private:
    void loadSettings();
    void saveSettings();
    /// Deja la línea de ffmpeg y el aviso de debajo al día de si el binario
    /// aparece o no.
    void updateFfmpegHint();

    QComboBox *m_backendCombo = nullptr;
    QComboBox *m_glModeCombo = nullptr;
    QComboBox *m_themeCombo = nullptr;
    QComboBox *m_radialSlots[kRadialSlotCount] = {};
    QLabel *m_hintLabel = nullptr;
    QLineEdit *m_ffmpegEdit = nullptr;
    QLabel *m_ffmpegHint = nullptr;
};

} // namespace nsp
