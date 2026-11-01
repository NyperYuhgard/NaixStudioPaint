#pragma once

#include "core/Document.h"

#include <QDialog>

class QComboBox;
class QLineEdit;
class QSpinBox;

namespace nsp {

/// Diálogo para crear un documento nuevo o redimensionar el lienzo.
/// Modo crear: nombre + ancho/alto + presets. Modo redimensionar: además
/// muestra el anclaje (dónde queda el contenido antiguo dentro del nuevo).
class NewDocumentDialog : public QDialog {
    Q_OBJECT
public:
    /// Muestra el diálogo en modo "nuevo documento". Devuelve true y rellena
    /// name/width/height si el usuario acepta.
    static bool getNewDocument(QWidget *parent, QString &name, int &width, int &height);

    /// Muestra el diálogo en modo "redimensionar". Devuelve true y rellena
    /// width/height/anchor si el usuario acepta.
    static bool getResizeCanvas(QWidget *parent, int &width, int &height, ResizeAnchor &anchor);

private:
    NewDocumentDialog(QWidget *parent, bool resizeMode, int initialWidth, int initialHeight);

    void populatePresets();
    void applyPreset(int index);

    bool m_resizeMode = false;
    QLineEdit *m_nameEdit = nullptr;
    QSpinBox *m_widthSpin = nullptr;
    QSpinBox *m_heightSpin = nullptr;
    QComboBox *m_presetCombo = nullptr;
    QComboBox *m_anchorCombo = nullptr;
};

} // namespace nsp
