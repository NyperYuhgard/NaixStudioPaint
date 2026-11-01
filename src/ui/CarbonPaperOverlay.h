#pragma once

#include <QImage>
#include <QPoint>
#include <QWidget>

class QLabel;
class QSlider;
class QToolButton;

namespace nsp {

/// Barra de control del papel carbón. Es un widget independiente dentro del
/// lienzo, SIEMPRE responsivo (nunca pasa los clics), incluso cuando la hoja
/// está en modo "paso de clics". Se puede arrastrar por su zona vacía.
class CarbonPaperControlBar : public QWidget {
    Q_OBJECT
public:
    explicit CarbonPaperControlBar(QWidget *parent = nullptr);

    void setOpacityPercent(int percent);
    void setMirrored(bool mirrored);
    void setPassThrough(bool passThrough);

signals:
    void opacityChanged(int percent);
    void mirrorToggled(bool mirrored);
    void passThroughToggled(bool passThrough);
    void loadRequested();
    void closeRequested();
    void moved(const QPoint &pos);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    QSlider *m_opacitySlider = nullptr;
    QLabel *m_opacityLabel = nullptr;
    QToolButton *m_mirrorButton = nullptr;
    QToolButton *m_lockButton = nullptr;
    QToolButton *m_loadButton = nullptr;
    QToolButton *m_closeButton = nullptr;
    bool m_dragging = false;
    QPoint m_lastGlobalPos;
};

/// Hoja de calco sobre el lienzo (hijo del CanvasWidget). Se ajusta
/// automáticamente al área del documento y la sigue al hacer zoom o paneo.
/// La hoja es translúcida (el lienzo se ve a través) con la imagen de
/// referencia encima. El control de opacidad afecta a la hoja Y a la imagen.
///
/// "Paso de clics": con el ratón bloqueado, la hoja ignora el input y se
/// dibuja por detrás sobre el lienzo (calcar). Sin el bloqueo, arrastrar
/// desplaza la imagen de referencia dentro del lienzo.
class CarbonPaperOverlay : public QWidget {
    Q_OBJECT
public:
    explicit CarbonPaperOverlay(QWidget *parent = nullptr);

    void loadImage();
    QString imagePath() const { return m_imagePath; }
    bool passThrough() const { return m_passThrough; }

    /// Activa/desactiva el paso de clics SOLO en la hoja. La barra de control
    /// se mantiene siempre responsiva para poder desbloquear.
    void setPassThrough(bool enable);

    void setVisible(bool visible) override;

signals:
    void passThroughChanged(bool passThrough);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    void syncGeometry();
    void applyPassThrough(bool enable);
    void loadImageFromPath(const QString &path);
    void saveSettings();
    void restoreSettings();

    CarbonPaperControlBar *m_bar = nullptr;
    QImage m_image;
    QString m_imagePath;
    bool m_mirrored = false;
    bool m_passThrough = false;
    int m_opacityPercent = 80;
    QPoint m_imageOffset;  ///< Desplazamiento manual de la referencia (px lienzo).
    QPoint m_barPos;       ///< Posición de la barra dentro del lienzo.
    QRectF m_fullDocRect;  ///< Área del documento en coords del lienzo.
    bool m_nudging = false;
    QPoint m_lastGlobalPos;
};

} // namespace nsp