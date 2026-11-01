#pragma once

#include "core/Layer.h"

#include <QColor>
#include <QImage>
#include <QPolygonF>
#include <QRectF>
#include <QRegion>
#include <QString>
#include <QTransform>
#include <QVector>

namespace nsp {

/// Punto de referencia al redimensionar el lienzo: dónde queda el contenido
/// antiguo dentro del nuevo.
enum class ResizeAnchor {
    TopLeft,
    TopCenter,
    TopRight,
    MidLeft,
    Center,
    MidRight,
    BottomLeft,
    BottomCenter,
    BottomRight
};

/// Documento con un lienzo de tamaño fijo definido por el usuario.
///
/// Todas las capas comparten el mismo buffer de tamaño `width() x height()`.
/// El píxel (0,0) del buffer coincide con el origen del documento; las
/// coordenadas de documento son las coordenadas de píxel de la imagen.
///
/// Las capas viven en un `QVector` que es el orden de pintado de abajo a arriba
/// y, a la vez, el árbol de carpetas ya aplanado: una carpeta ocupa el puesto
/// inmediatamente anterior al de sus hijos contiguos. Mantener ese invariant
/// es lo que permite que `layers()`, `layerAt()` y compañía sigan siendo un
/// vector plano para las herramientas mientras la interfaz pinta un árbol.
///
/// El dibujo puede partirse en fotogramas, que son cada uno su mazo completo.
/// Todo lo que mira las capas —herramientas, lienzo, dock— lo hace al mazo del
/// fotograma actual a través de `layers()`, que delega; con un solo fotograma
/// el documento se comporta exactamente como se comportaba sin ellos.
class Document {
public:
    /// Un fotograma: el mazo que se pinta en ese momento, cuál de sus entradas
    /// está activa y cuántos golpes de reloj se queda en pantalla. Copiar uno es
    /// barato: las capas comparten sus buffers hasta que alguien escribe dentro.
    ///
    /// Las capas de fotogramas distintos repiten `id` a propósito. Es lo que
    /// permite que la lista de capas conserve la fila seleccionada al pasar de un
    /// fotograma a otro: el mismo número es la misma capa dibujada en otro
    /// momento.
    struct Frame {
        QVector<Layer> layers;
        int activeLayer = 0;
        int duration = 1;
    };

    Document(int width = 1920, int height = 1080, const QString &name = QStringLiteral("Sin título"));

    int width() const { return m_width; }
    int height() const { return m_height; }
    QSize size() const { return QSize(m_width, m_height); }
    /// Lienzo completo en coordenadas de documento.
    QRectF canvasRect() const { return QRectF(0, 0, m_width, m_height); }

    QString name() const { return m_name; }
    void setName(const QString &name) { m_name = name; }

    /// Redimensiona el lienzo conservando el contenido según `anchor`.
    /// La selección se recorta a los nuevos límites.
    void resizeCanvas(int newWidth, int newHeight, ResizeAnchor anchor = ResizeAnchor::Center);

    /// El mazo del fotograma actual. Es la vista con la que trabaja todo el
    /// mundo: herramientas, lienzo y lista de capas no saben nada de tiempo.
    QVector<Layer> &layers() { return capas(); }
    const QVector<Layer> &layers() const { return capas(); }

    /// Entradas del mazo del fotograma actual, carpetas incluidas.
    int layerCount() const { return capas().size(); }
    /// Capas de píxel, que son las únicas que pueden quedar activas.
    int rasterLayerCount() const;
    int activeLayerIndex() const { return activo(); }
    /// Una carpeta no se puede activar: si `index` lo es, se toma la primera
    /// capa de píxel anterior. Las herramientas nunca reciben una carpeta.
    void setActiveLayer(int index);
    Layer *activeLayer();
    const Layer *activeLayer() const;

    Layer *layerAt(int index);
    const Layer *layerAt(int index) const;

    void addLayer(const QString &name, qint64 parent = 0);
    void addFolder(const QString &name, qint64 parent = 0);
    void addLayerWithImage(const QString &name, const QImage &image,
                           const QPoint &offset = QPoint(), qint64 parent = 0);
    /// Si `index` es una carpeta se borra el contenedor y sus hijos suben a
    /// la carpeta de arriba; nunca se borran los hijos.
    void removeLayer(int index);
    /// Una carpeta se duplica con su bloque dentro.
    void duplicateLayer(int index);
    /// Mueve la entrada (con su bloque si es carpeta) y le asigna el padre que
    /// le corresponde en el sitio nuevo.
    void moveLayer(int fromIndex, int toIndex);
    /// Mete o saca la entrada en la carpeta `parent` (0 = raíz), colocándola al
    /// final del bloque de destino.
    void setLayerParent(int index, qint64 parent);
    /// Alias explícito de removeLayer sobre una carpeta.
    void deleteFolder(int index) { removeLayer(index); }
    /// Hornea la capa de `index` sobre la que tiene justo debajo y la quita.
    /// No hace nada si la entrada es una carpeta, si no tiene nada debajo o si
    /// lo de debajo es otra carpeta.
    void mergeDown(int index);
    /// Devuelve a la raíz las entradas cuyo `parentId` no es una carpeta que
    /// vaya delante de ellas: un archivo tocado a mano, un importado a medias o
    /// un id repetido dejarían la capa invisible en la lista de capas, pintando
    /// pero sin fila. Se llama al terminar de cargar cualquier mazo que no se
    /// haya construido con las operaciones de esta clase. Devuelve cuántas se
    /// corrigieron.
    int reparentOrphans();
    /// Sustituye el mazo por `nuevoOrden` guardando el undo previo. Es el salto
    /// que hace el arrastre del dock: allí el orden nuevo lo decide el árbol de
    /// Qt, aquí solo se valida que sea el mismo número de entradas.
    void applyLayerOrder(const QVector<Layer> &nuevoOrden);

    int layerIndexById(qint64 id) const;
    /// Primera entrada que queda fuera del bloque abierto en `index`; para una
    /// capa normal es `index + 1`.
    int blockEnd(int index) const;
    /// false si la entrada está oculta o alguna carpeta que la contiene lo está.
    bool effectivelyVisible(int index) const;
    /// Identificador nuevo. Los cargadores lo usan para repartir ids y luego
    /// llaman a reserveId() con el mayor que traiga el archivo.
    qint64 nextLayerId() { return m_nextLayerId++; }
    void reserveId(qint64 id) { m_nextLayerId = qMax(m_nextLayerId, id + 1); }

    /// Combina todas las capas visibles en una imagen del tamaño del canvas.
    QImage compositeImage() const;

    /// Bounding box en coordenadas de documento del contenido pintado
    /// (píxeles con alpha > 0) unido con la página completa.
    QRectF contentBounds() const;

    QColor backgroundColor() const { return m_backgroundColor; }
    void setBackgroundColor(const QColor &color) { m_backgroundColor = color; }

    // ---- Fotogramas ----
    //
    // Un documento tiene siempre al menos uno. Con uno solo nada de esto se
    // nota: las herramientas, el lienzo y la lista de capas siguen viendo el
    // mazo de siempre a través de `layers()`.
    int frameCount() const { return m_frames.size(); }
    int currentFrameIndex() const { return m_currentFrame; }
    /// Cambia el fotograma actual. Un flotante sin confirmar se cancela, no se
    /// compone: el contenido vuelve a su sitio en el fotograma de origen antes
    /// de cambiar de mazo.
    void setCurrentFrame(int index);
    /// Inserta detrás del actual un fotograma con el mazo copiado tal cual y
    /// pasa a él. Es lo mismo que duplicar el propio, y está separado porque
    /// el atajo de la línea de tiempo lo pide sin saber qué índice tiene.
    /// Las capas conservan su `id`, que es lo que deja la fila seleccionada en
    /// la lista de capas al cambiar de fotograma.
    void addFrame();
    /// Copia el fotograma `index`, lo pone justo después y lo deja como actual.
    void duplicateFrame(int index);
    /// Quita el fotograma. El último no se borra: un lienzo sin mazo no es un
    /// documento. Si era el actual se pasa al vecino más cercano.
    void removeFrame(int index);
    /// Reordena los fotogramas (no las capas de dentro).
    void moveFrame(int fromIndex, int toIndex);
    /// Deja el fotograma en blanco conservando su mazo: el mismo orden, los
    /// mismos nombres, las mismas carpetas; solo se vacían los píxeles.
    void clearFrame(int index);
    /// Cuántos golpes de reloj de la reproducción se queda en pantalla.
    int frameDuration(int index) const;
    void setFrameDuration(int index, int ticks);
    /// El fotograma tal cual, para quien necesite mirar algo que no es el
    /// mazo actual (la exposición que pinta el badge de la línea de tiempo).
    const Frame &frame(int index) const { return m_frames[index]; }
    /// Combina las capas de un fotograma cualquiera, sin fondo ni flotante:
    /// son las miniaturas de la línea de tiempo, que no pueden esperar a que
    /// se cambie de fotograma para dibujarse.
    QImage compositeFrame(int index) const;
    /// El fotograma puesto en el mundo exterior: las capas de `compositeFrame`
    /// sobre el fondo del documento. Es lo que escriben las exportaciones.
    QImage exportedFrame(int index) const;

    /// Instala en el fotograma actual el mazo y la exposición que trae un
    /// archivo, sin empujar undo: se llama con el historial recién borrado. El
    /// documento nace con un fotograma, y ese es el que reemplaza el primero
    /// del archivo.
    void setLoadedFrame(const QVector<Layer> &deck, int duration = 1);
    /// Añade al final un fotograma con ese mazo y esa exposición y lo deja como
    /// actual: los mazos siguientes del archivo entran por aquí. La capa activa
    /// de cada uno se le pone después con `setActiveLayer()`, que es como se
    /// queda en el fotograma que se acaba de instalar.
    void appendLoadedFrame(const QVector<Layer> &deck, int duration = 1);
    /// Repara el árbol de todos los fotogramas, no solo el actual: en un
    /// archivo animado cualquiera puede traer un padre que no vaya delante
    /// suyo. Devuelve cuántas entradas se corrigieron.
    int reparentOrphansAllFrames();

    // ---- Selección (región a exportar / transformar) ----
    bool hasSelection() const { return m_hasSelection; }
    QRegion selection() const { return m_selection; }
    void setSelection(const QRegion &region) { m_hasSelection = !region.isEmpty(); m_selection = region; }

    /// Cuadrilátero de una selección deformada (coords de documento). Vacío
    /// cuando la selección es un rectángulo puro. Se conserva para seguir
    /// manipulando la selección deformada sin tener que volver a crearla.
    QPolygonF selectionQuad() const { return m_selectionQuad; }
    void setSelectionQuad(const QPolygonF &quad) { m_selectionQuad = quad; }

    /// Contorno de una selección libre (lazo): polígono en coords de
    /// documento que recorta el contenido al transformarlo. Vacío cuando la
    /// selección es rectangular (entonces se usa su caja).
    QPolygonF selectionOutline() const { return m_selectionOutline; }
    void setSelectionOutline(const QPolygonF &outline) { m_selectionOutline = outline; }

    void clearSelection()
    {
        m_hasSelection = false;
        m_selection = QRegion();
        m_selectionQuad = QPolygonF();
        m_selectionOutline = QPolygonF();
        // El flotante se descarta sin componer: llama a commitFloating() o
        // cancelFloating() antes según el contexto.
        m_hasFloating = false;
        m_floatingImage = QImage();
        m_floatingOrigRect = QRectF();
        m_floatingOrigQuad = QPolygonF();
        m_floatingQuad = QPolygonF();
        m_floatingOutline = QPolygonF();
    }
    /// Invierte la selección sobre todo el canvas.
    void invertSelection();
    /// true si la selección es exactamente un rectángulo único (necesario
    /// para mover/redimensionar contenido sin máscara).
    bool selectionIsRect() const { return m_selectionQuad.isEmpty() && m_selection.rectCount() == 1; }
    /// Bounding box de la selección en coordenadas de documento.
    QRect selectionBounds() const { return m_selection.boundingRect(); }

    // ---- Selección flotante (contenido en "capa temporal") ----
    //
    // Al transformar (mover/escalar/deformar) una selección, el contenido se
    // CORTE de la capa activa y queda flotando por encima de todo. La capa no
    // se vuelve a tocar hasta confirmar (commitFloating) o cancelar
    // (cancelFloating). Así, colocar un trazo sobre otro y volver a moverlo
    // no destruye el trazo de debajo: solo se mezcla al confirmar.
    bool hasFloatingSelection() const { return m_hasFloating; }
    const QImage &floatingImage() const { return m_floatingImage; }
    /// Bbox (coords de documento) donde se cortó el contenido: el flotante
    /// está anclado a ese rectángulo.
    QRectF floatingOrigRect() const { return m_floatingOrigRect; }
    /// Cuadrilátero de origen del corte (TL,TR,BR,BL del bbox).
    QPolygonF floatingOrigQuad() const { return m_floatingOrigQuad; }
    /// Colocación actual del flotante (coords de documento).
    QPolygonF floatingQuad() const { return m_floatingQuad; }
    /// Pone la colocación del flotante, pero solo si la deformación es sana.
    /// Un cuadrilátero partido sobre sí mismo, o tan estirado que su proyección
    /// se salga de `floatingBounds()`, hace que `quadToQuad` devuelva una
    /// matriz con los términos de perspectiva por las nubes: la huella del
    /// contenido se va a cientos de millones de píxeles y el `QRegion` y el
    /// pintado de encima se comen la memoria del equipo. Lo que no pase la
    /// prueba se rechaza sin tocar nada y devuelve false, así que el gesto se
    /// queda en el último sitio bueno.
    bool setFloatingQuad(const QPolygonF &quad);
    /// La caja donde puede acabar el flotante: el lienzo con un margen ancho
    /// —de sobra para sacarlo fuera y volver—, pero acotado. Es el techo de lo
    /// que puede medir la huella transformada, y por tanto de lo que gasta.
    QRectF floatingBounds() const;
    /// Contorno de forma libre en el momento del corte (vacío si era rect).
    QPolygonF floatingOutline() const { return m_floatingOutline; }
    /// Transformación que coloca el flotante (origen -> colocación actual).
    QTransform floatingTransform() const;
    /// Huella actual del flotante en coords de documento: el contorno libre
    /// transformado o el cuadrilátero actual si era rectangular.
    QPolygonF floatingCurrentOutline() const;

    /// Corta el contenido de la selección actual de la capa activa y lo deja
    /// flotando. La capa queda con el contenido recortado; los píxeles
    /// originales solo viven en la imagen flotante hasta commit/cancel.
    bool beginFloating();
    /// Compone el flotante sobre la capa activa en su colocación actual.
    void commitFloating();
    /// Restaura el contenido original (devuelve el flotante a su corte) y
    /// descarta el estado flotante. Equivalente a Esc sin confirmar.
    void cancelFloating();

    // ---- Undo/Redo ----
    // Los trazos empujan un snapshot antes de pintar. Las operaciones
    // estructurales (añadir, duplicar, mover, quitar capas) empujan el suyo,
    // que es el mazo entero: al volver atrás se recuperan también el nombre,
    // la visibilidad, el modo y el orden, no solo los píxeles. La foto abarca
    // todos los fotogramas, así que borrar uno o moverlo también se deshace.
    // Cambiar el tamaño del lienzo sí limpia el historial, porque los buffers
    // guardados dejan de ser compatibles.
    void pushUndo();
    bool canUndo() const { return !m_undoStack.isEmpty(); }
    bool canRedo() const { return !m_redoStack.isEmpty(); }
    void undo();
    void redo();
    void clearUndoHistory() { m_undoStack.clear(); m_redoStack.clear(); }

    /// Capa mudable por índice. Es la puerta recomendada para escribir dentro
    /// de una capa: deja claro dónde se muta el documento.
    Layer &mutableLayer(int index) { return capas()[index]; }

private:
    struct UndoState {
        QVector<Frame> frames;
        int currentFrame;
    };
    /// Foto del estado actual, tal como lo guarda el historial.
    UndoState snapshot() const;

    QVector<UndoState> m_undoStack;
    QVector<UndoState> m_redoStack;
    static constexpr int kMaxUndoDepth = 30;
    /// Compone el tramo [from, to) de `deck`. Una carpeta pass-through pinta a
    /// sus hijos uno encima de otro, como si no estuviera; cualquier otra cosa
    /// (opacidad, modo, oculta) los compone antes en un buffer del tamaño del
    /// lienzo y compone ese bloque con lo suyo.
    void paintRange(QPainter &p, const QVector<Layer> &deck, int from, int to) const;
    /// Dónde hay que meter una entrada para que quede dentro de `parent` (0 =
    /// raíz), conservando el invariant del árbol aplanado.
    int insertionIndexFor(qint64 parent) const;
    /// true si `parent` es la propia entrada o una descendiente suya: meter una
    /// carpeta dentro de sí misma rompería el mazo.
    bool isDescendantOrSelf(int index, qint64 parent) const;
    // Las tres versiones con mazo explícito son las que usan tanto el fotograma
    // actual como uno cualquiera al pintar: las públicas delegan en ellas con
    // el mazo actual.
    static int layerIndexIn(const QVector<Layer> &deck, qint64 id);
    static int blockEndIn(const QVector<Layer> &deck, int index);
    static bool effectivelyVisibleIn(const QVector<Layer> &deck, int index);
    /// El cuerpo de reparentOrphans(): repara el mazo que le den, que en la
    /// carga de un archivo animado no es uno sino todos.
    static int reparentIn(QVector<Layer> &deck);
    int m_width;
    int m_height;
    QString m_name;
    QVector<Frame> m_frames;
    int m_currentFrame = 0;
    /// El mazo y la capa activa del fotograma actual. Es la única forma de
    /// tocarlos: todo lo que no sea la gestión de fotogramas trabaja aquí.
    QVector<Layer> &capas() { return m_frames[m_currentFrame].layers; }
    const QVector<Layer> &capas() const { return m_frames[m_currentFrame].layers; }
    int &activo() { return m_frames[m_currentFrame].activeLayer; }
    int activo() const { return m_frames[m_currentFrame].activeLayer; }
    qint64 m_nextLayerId = 1;
    QColor m_backgroundColor = Qt::transparent;
    bool m_hasSelection = false;
    QRegion m_selection;
    QPolygonF m_selectionQuad;
    QPolygonF m_selectionOutline;

    bool m_hasFloating = false;
    int m_floatingUndoMark = -1;
    QImage m_floatingImage;
    QRectF m_floatingOrigRect;
    QPolygonF m_floatingOrigQuad;
    QPolygonF m_floatingQuad;
    QPolygonF m_floatingOutline;
};

} // namespace nsp
