#pragma once

#include <QDockWidget>

class QRadioButton;
class QSlider;
class QLabel;

namespace nsp {

class MagicWandTool;

/// Dock derecho con los ajustes de la varita mágica: modo de selección,
/// tolerancia y fuente de muestreo. Se muestra/oculta al cambiar de herramienta.
class MagicWandDock : public QDockWidget {
    Q_OBJECT
public:
    explicit MagicWandDock(QWidget *parent = nullptr);

    void setTool(MagicWandTool *tool);

public slots:
    void syncFromTool();

private slots:
    void onModeChanged();
    void onToleranceChanged(int value);
    void onSampleChanged();

private:
    MagicWandTool *m_tool = nullptr;
    QRadioButton *m_contiguousRadio = nullptr;
    QRadioButton *m_allSimilarRadio = nullptr;
    QRadioButton *m_emptySpaceRadio = nullptr;
    QSlider *m_toleranceSlider = nullptr;
    QLabel *m_toleranceLabel = nullptr;
    QRadioButton *m_compositeRadio = nullptr;
    QRadioButton *m_activeLayerRadio = nullptr;
    bool m_updating = false;
};

} // namespace nsp
