#pragma once

#include <QDockWidget>

class QCheckBox;
class QComboBox;
class QSlider;
class QSpinBox;

namespace nsp {

class CanvasWidget;

/// Controles de asistencia de dibujo: estabilizador, simetría
/// espejo/radial y guías de perspectiva.
class GuideDock : public QDockWidget {
    Q_OBJECT
public:
    explicit GuideDock(QWidget *parent = nullptr);

    void setCanvas(CanvasWidget *canvas);

private slots:
    void onStabilizerChanged(int value);
    void onMirrorH(bool checked);
    void onMirrorV(bool checked);
    void onRadialChanged(int value);
    void onPerspectiveModeChanged(int index);
    void onSnapToleranceChanged(int value);
    void onCenterReset();

private:
    CanvasWidget *m_canvas = nullptr;

    QSlider *m_stabilizerSlider = nullptr;
    QSlider *m_snapSlider = nullptr;
    QCheckBox *m_mirrorH = nullptr;
    QCheckBox *m_mirrorV = nullptr;
    QSpinBox *m_radialSpin = nullptr;
    QComboBox *m_perspectiveCombo = nullptr;
};

} // namespace nsp
