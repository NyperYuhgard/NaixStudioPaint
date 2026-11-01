#pragma once

#include <QWidget>

class QSlider;
class QLabel;

namespace nsp {

class ToolManager;

/// Barra inferior con las opciones de la herramienta activa: tamaño,
/// opacidad, dureza, espaciado y tolerancia del relleno.
class BrushOptionsBar : public QWidget {
    Q_OBJECT
public:
    explicit BrushOptionsBar(QWidget *parent = nullptr);

    void setToolManager(ToolManager *manager);

private slots:
    void onSizeChanged(int value);
    void onOpacityChanged(int value);
    void onHardnessChanged(int value);
    void onSpacingChanged(int value);

private:
    void syncFromToolManager();

    ToolManager *m_toolManager = nullptr;
    QSlider *m_sizeSlider = nullptr;
    QSlider *m_opacitySlider = nullptr;
    QSlider *m_hardnessSlider = nullptr;
    QSlider *m_spacingSlider = nullptr;
    QLabel *m_sizeLabel = nullptr;
    QLabel *m_opacityLabel = nullptr;
    QLabel *m_hardnessLabel = nullptr;
    QLabel *m_spacingLabel = nullptr;
    bool m_updating = false;
};

} // namespace nsp
