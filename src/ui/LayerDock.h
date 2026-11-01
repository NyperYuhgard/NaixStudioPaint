#pragma once

#include "core/Layer.h"

#include <QColor>
#include <QDockWidget>
#include <QHash>
#include <QPixmap>
#include <QSet>

class QComboBox;
class QLabel;
class QSlider;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace nsp {

class Document;
class LayerRowDelegate;

/// La lista de capas, en árbol y con miniatura.
///
/// Cada fila se corresponde con una entrada del mazo del documento y tiene tres
/// columnas: el ojo, la miniatura y el nombre con su flecha de carpeta. La
/// lista no usa la indentación del árbol, que se comería el hueco del ojo: los
/// ojos se mantienen en su línea y lo que corre hacia la derecha según la
/// carpeta que lo contiene es la miniatura con su nombre. Abrir y cerrar es
/// cosa de la flecha de esa misma fila.
///
/// El árbol se reconstruye entero en cada cambio y el documento no emite
/// señales por capa: veinte filas cuesta menos de sincronizar que un modelo
/// propio. Lo que sobrevive a la reconstrucción son las carpetas desplegadas,
/// la fila seleccionada y la caché de miniaturas, todo indexado por el
/// identificador de la capa.
class LayerDock : public QDockWidget {
    Q_OBJECT
public:
    explicit LayerDock(QWidget *parent = nullptr);

    void setDocument(Document *document);
    Document *document() const { return m_document; }

    /// Cambio de tema: la barra de botones lleva el icono asignado una vez y no
    /// se entera sola, y las miniaturas se hicieron con los colores de antes.
    /// La llama MainWindow al aplicar el tema, igual que con sus acciones.
    void applyTheme();

    /// Miniatura de la capa `id` con el ojo puesto o quitado. Se calcula la
    /// primera vez que hace falta y se guarda hasta que cambia el contenido.
    QPixmap thumbnail(qint64 id, bool visible);

public slots:
    void refresh();
    /// Cambió lo pintado (un trazo, un deshacer): hay que rehacer las
    /// miniaturas de lo que haya cambiado.
    void onContentChanged();

signals:
    void activeLayerChanged(int index);
    /// El documento cambió (visibilidad, opacidad, borrado de capa…): el lienzo
    /// debe repintarse.
    void documentChanged();

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;

private slots:
    void onAddLayer();
    void onAddFolder();
    void onDuplicate();
    void onMergeDown();
    void onRemove();
    void onMoveUp();
    void onMoveDown();
    void onOpacityPressed();
    void onOpacityChanged(int value);
    void onBlendChanged(int index);
    void onSelectionChanged();
    void onItemChanged(QTreeWidgetItem *item, int column);
    void onItemDoubleClicked(QTreeWidgetItem *item, int column);
    void onRowsMoved();
    void showMenu(const QPoint &pos);

private:
    void buildToolbar();
    void buildControls();
    void anidar(QTreeWidgetItem *bajo, qint64 padre, int profundidad);
    void rellenar(QTreeWidgetItem *item, int index, int profundidad);
    void volcar(QTreeWidgetItem *bajo, qint64 padre, QVector<Layer> &salida);
    void updateUiState();
    /// Si la carpeta `id` tiene que salir abierta: las primeras veces, todas;
    /// después, las que el autor dejó abiertas.
    bool carpetaAbierta(qint64 id) const;
    void toggleVisibility(int index);
    /// Índice del mazo de la fila seleccionada, o -1.
    int currentIndex() const;
    void setColorTag(int index, const QColor &color);

    Document *m_document = nullptr;
    QTreeWidget *m_tree = nullptr;
    LayerRowDelegate *m_delegate = nullptr;
    QToolButton *m_addBtn = nullptr;
    QToolButton *m_addFolderBtn = nullptr;
    QToolButton *m_duplicateBtn = nullptr;
    QToolButton *m_mergeBtn = nullptr;
    QToolButton *m_upBtn = nullptr;
    QToolButton *m_downBtn = nullptr;
    QToolButton *m_removeBtn = nullptr;
    QSlider *m_opacitySlider = nullptr;
    QLabel *m_opacityLabel = nullptr;
    QComboBox *m_blendCombo = nullptr;
    /// Miniaturas ya calculadas, por identificador y estado del ojo.
    QHash<QString, QPixmap> m_miniaturas;
    /// De qué estaba hecha cada miniatura: la revisión de la capa y el buffer del
    /// que salió. Pintar en sitio mueve la revisión; copiar la capa se lleva las
    /// dos cosas juntas, que es lo que permite compartir una miniatura entre una capa
    /// y su duplicado. Ninguna de las dos por separado vale.
    struct Vista {
        qint64 revision = -1;
        const void *buffer = nullptr;
    };
    QHash<qint64, Vista> m_vistas;
    /// Carpetas abiertas, por identificador: sobreviven a la reconstrucción.
    QSet<qint64> m_expandidas;
    /// Si `m_expandidas` viene de una pasada anterior o todavía no se ha
    /// capturado nada: la primera vez las carpetas salen abiertas.
    bool m_hayExpansiones = false;
    /// El nivel más hondo de la lista actual. Es lo que se le reserva a la
    /// columna de la miniatura para que quepa el sangrado de las filas dentro de
    /// una carpeta.
    int m_profundidadMax = 0;
    bool m_refreshing = false;
};

} // namespace nsp
