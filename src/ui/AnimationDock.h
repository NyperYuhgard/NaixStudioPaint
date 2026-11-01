#pragma once

#include <QDockWidget>
#include <QHash>
#include <QRect>
#include <QSize>
#include <QWidget>

class QScrollArea;
class QSpinBox;
class QAbstractScrollArea;
class QLabel;
class QToolButton;
class QTimer;
class QWheelEvent;

namespace nsp {

class Document;

/// La tira de fotogramas: uno por celda, con su miniatura y su número.
///
/// Es un widget pelado y no una vista con modelo: lo que hay dentro de cada
/// celda es el fotograma compuesto por el documento, y la tira entera mide
/// `n × ancho de celda` para que quepa en el `QScrollArea` que la lleva. Se
/// repinta al completo cuando cambia algo; con unos pocos cientos de
/// fotogramas eso sale más barato que tener un modelo.
///
/// Las miniaturas se cachean por índice y se echan abajo si cambia la
/// estructura, que es lo que descoloca los índices. Mientras la estructura no
/// se mueve, lo que decide es la firma del mazo: la revisión y el buffer de
/// cada capa, en orden.
class FrameStrip : public QWidget {
    Q_OBJECT
public:
    explicit FrameStrip(QWidget *parent = nullptr);

    void setDocument(Document *document);

    QSize sizeHint() const override;

    /// Tira la caché: la próxima pintura rehace todas las miniaturas. Hay que
    /// llamarla cuando cambió el número de fotogramas o su orden.
    void invalidar();

    /// Área que la lleva: la rueda de la tira se traduce en su barra horizontal.
    void setArea(QAbstractScrollArea *area) { m_area = area; }

signals:
    void frameSelected(int index);
    /// Doble clic sobre la celda: pide cambiar la exposición del fotograma.
    void exposureRequested(int index);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    int celdaEn(const QPoint &pos) const;
    QRect rectCelda(int index) const;
    QRect rectMiniatura(int index) const;
    const QPixmap &miniatura(int index);

    Document *m_document = nullptr;
    QAbstractScrollArea *m_area = nullptr;
    struct Guardada {
        QPixmap pixmap;
        quint64 firma = 0;
    };
    QHash<int, Guardada> m_miniaturas;
};

/// La línea de tiempo del documento: los fotogramas, la reproducción y las
/// operaciones de mazo.
///
/// Va abajo, en su propio dock, y no compite con la pila de la derecha. Con un
/// documento de un solo fotograma sigue siendo útil (es donde se añade el
/// segundo), pero no estorba: nace oculta y el diseño se guarda como lo deja
/// cada uno.
class AnimationDock : public QDockWidget {
    Q_OBJECT
public:
    explicit AnimationDock(QWidget *parent = nullptr);

    void setDocument(Document *document);
    Document *document() const { return m_document; }

    /// Cambio de tema: los botones de la barra llevan el icono asignado una vez
    /// y las miniaturas se hicieron con los colores de antes.
    void applyTheme();

    /// Velocidad de la reproducción, la que trae el dial de la barra.
    int fps() const;

    /// Pone la velocidad sin tocar las preferencias. Es para un archivo que
    /// llega con su propia cadencia —un GIF—, no para una decisión del usuario.
    void setFps(int fps);

    /// Está sonando la película. Lo pregunta el menú para cambiar el icono de
    /// su propia entrada.
    bool playing() const { return m_playing; }

    /// Radio de la cebolla pedido por el usuario: 0 si está apagada. Es lo que
    /// escucha el lienzo.
    int onionRadius() const;

public slots:
    /// Refresca la tira después de un cambio de estructura (se añadió, movió o
    /// borró un fotograma, o se deshizo algo): los índices dejan de valer y las
    /// miniaturas se rehacen todas.
    void refresh();

    /// Cambió lo pintado: solo hay que repintar. La firma de cada mazo decide
    /// qué fotogramas necesitan volver a componerse, que suelen ser uno o dos.
    void onContentChanged();

    // Navegación. Son slots para que los atajos del programa (`.` y `,`) y las
    // entradas del menú caigan aquí sin duplicar la lógica.
    void goFirst();
    void goPrevious();
    void goNext();
    void goLast();
    void togglePlay();
    void addFrame();
    void duplicateFrame();
    void clearFrame();
    void removeFrame();

signals:
    /// Cambió el fotograma actual: hay que recomponer el lienzo y refrescar la
    /// lista de capas, que ahora enseña otro mazo.
    void frameChanged(int index);
    /// El usuario tocó la cebolla: radio 0 apagada, 1 a 3 fotogramas por lado.
    void onionChanged(int radius);

private slots:
    void onStripSelection(int index);
    void onExposureRequested(int index);
    void onFpsChanged(int value);
    void onOnionToggled(bool on);
    void onOnionRadiusChanged(int value);
    void onTick();

private:
    void buildToolbar();
    void updateUiState();
    /// Rearma el disparo para el tiempo que va a estar en pantalla el
    /// fotograma actual.
    void armarTick();
    void ponerFotograma(int index);

    Document *m_document = nullptr;
    FrameStrip *m_strip = nullptr;
    QScrollArea *m_scroll = nullptr;
    QToolButton *m_firstBtn = nullptr;
    QToolButton *m_prevBtn = nullptr;
    QToolButton *m_playBtn = nullptr;
    QToolButton *m_nextBtn = nullptr;
    QToolButton *m_lastBtn = nullptr;
    QToolButton *m_addBtn = nullptr;
    QToolButton *m_duplicateBtn = nullptr;
    QToolButton *m_clearBtn = nullptr;
    QToolButton *m_removeBtn = nullptr;
    QSpinBox *m_fpsSpin = nullptr;
    QToolButton *m_onionBtn = nullptr;
    QSpinBox *m_onionSpin = nullptr;
    QLabel *m_position = nullptr;
    QTimer *m_tick = nullptr;
    bool m_playing = false;
};

} // namespace nsp
