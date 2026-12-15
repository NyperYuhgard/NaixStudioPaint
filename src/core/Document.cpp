#include "core/Document.h"

#include <QHash>
#include <QPainter>

#include <cmath>

namespace nsp {

Document::Document(int width, int height, const QString &name)
    : m_width(width)
    , m_height(height)
    , m_name(name)
{
    // El primer fotograma antes que nada: `capas()` no tiene a dónde señalar
    // sin él, y un documento sin mazo no existe.
    m_frames.append(Frame());
    addLayer(QStringLiteral("Fondo"));
    // El fondo no es una acción que se pueda deshacer: deshacer hasta un
    // documento sin capas no tiene a dónde volver, y el primer Ctrl+Z de la
    // sesión se quedaba sin layers y sin documento.
    m_undoStack.clear();
}

namespace {

QPoint contentPlacement(int oldW, int oldH, int newW, int newH, ResizeAnchor anchor)
{
    const int extraX = newW - oldW;
    const int extraY = newH - oldH;
    switch (anchor) {
    case ResizeAnchor::TopLeft:
        return QPoint(0, 0);
    case ResizeAnchor::TopCenter:
        return QPoint(extraX / 2, 0);
    case ResizeAnchor::TopRight:
        return QPoint(extraX, 0);
    case ResizeAnchor::MidLeft:
        return QPoint(0, extraY / 2);
    case ResizeAnchor::Center:
        return QPoint(extraX / 2, extraY / 2);
    case ResizeAnchor::MidRight:
        return QPoint(extraX, extraY / 2);
    case ResizeAnchor::BottomLeft:
        return QPoint(0, extraY);
    case ResizeAnchor::BottomCenter:
        return QPoint(extraX / 2, extraY);
    case ResizeAnchor::BottomRight:
        return QPoint(extraX, extraY);
    }
    return QPoint(extraX / 2, extraY / 2);
}

} // namespace

void Document::resizeCanvas(int newWidth, int newHeight, ResizeAnchor anchor)
{
    newWidth = qMax(1, newWidth);
    newHeight = qMax(1, newHeight);
    if (newWidth == m_width && newHeight == m_height)
        return;

    clearUndoHistory();
    // El flotante es un recorte del tamaño viejo: si se queda, al confirmar
    // pintaría sobre el lienzo nuevo con las coordenadas torcidas.
    cancelFloating();
    const QPoint placement = contentPlacement(m_width, m_height, newWidth, newHeight, anchor);

    // La caja vieja puesta donde dice el ancla; lo que cae dentro del lienzo
    // nuevo es lo que se conserva. Intersectar sirve igual para crecer que
    // para encoger, que es justo cuando el ancla importa: al encoger con
    // Center debe quedar el centro, no la esquina superior izquierda.
    const QRect viejo(placement, QSize(m_width, m_height));
    const QRect visible = viejo.intersected(QRect(0, 0, newWidth, newHeight));

    // El lienzo es uno solo para todos los fotogramas, así que el mismo
    // recorte se aplica mazo tras mazo.
    for (Frame &frame : m_frames) {
        for (Layer &layer : frame.layers) {
            QImage resized(newWidth, newHeight, QImage::Format_ARGB32_Premultiplied);
            resized.fill(Qt::transparent);
            if (!visible.isEmpty()) {
                QPainter p(&resized);
                p.drawImage(visible, layer.image(), visible.translated(-placement));
                p.end();
            }
            layer.image() = resized;
        }
    }
    m_width = newWidth;
    m_height = newHeight;

    // Recortar la selección a los nuevos límites.
    if (m_hasSelection) {
        m_selection &= QRegion(0, 0, newWidth, newHeight);
        if (m_selection.isEmpty())
            clearSelection();
        else {
            m_selectionQuad.clear();
            m_selectionOutline.clear();
        }
    }
}

void Document::setCurrentFrame(int index)
{
    index = qBound(0, index, m_frames.size() - 1);
    if (index == m_currentFrame)
        return;
    // El recorte flotante es contenido del mazo que se deja: si se quedara
    // suelto, al confirmar escribiría encima de la capa del fotograma nuevo.
    cancelFloating();
    m_currentFrame = index;
}

void Document::addFrame()
{
    duplicateFrame(m_currentFrame);
}

void Document::duplicateFrame(int index)
{
    if (index < 0 || index >= m_frames.size())
        return;
    pushUndo();
    // La copia entra con los mismos ids y en el mismo orden: son la misma capa
    // dibujada en otro momento, y así la lista de capas conserva la fila
    // seleccionada al cambiar de fotograma. Los buffers siguen compartidos
    // hasta que alguien pinte dentro, que es lo que hace barato duplicar.
    Frame copia = m_frames[index];
    m_frames.insert(index + 1, std::move(copia));
    m_currentFrame = index + 1;
}

void Document::removeFrame(int index)
{
    if (index < 0 || index >= m_frames.size() || m_frames.size() == 1)
        return;                     // sin mazo no hay documento
    if (index == m_currentFrame)
        cancelFloating();           // el recorte vive en el fotograma que se va
    pushUndo();
    m_frames.removeAt(index);
    // El que se queda en pantalla es el que pasó a ocupar su puesto; si era el
    // último, el anterior.
    if (m_currentFrame > index)
        --m_currentFrame;
    m_currentFrame = qBound(0, m_currentFrame, m_frames.size() - 1);
}

void Document::moveFrame(int fromIndex, int toIndex)
{
    if (fromIndex < 0 || fromIndex >= m_frames.size())
        return;
    toIndex = qBound(0, toIndex, m_frames.size());
    if (toIndex == fromIndex || toIndex == fromIndex + 1)
        return;

    pushUndo();
    // Se saca primero y el hueco se recalcula después: con el fotograma fuera,
    // todo lo de detrás vale uno menos, y lo que estaba en pantalla tiene que
    // seguir estándolo.
    Frame movido = m_frames.takeAt(fromIndex);
    int destino = (toIndex > fromIndex) ? toIndex - 1 : toIndex;
    destino = qBound(0, destino, m_frames.size());

    int actual = m_currentFrame;
    if (actual == fromIndex)
        actual = destino;
    else {
        if (actual > fromIndex)
            --actual;
        if (destino <= actual)
            ++actual;
    }
    m_frames.insert(destino, std::move(movido));
    m_currentFrame = actual;
}

void Document::clearFrame(int index)
{
    if (index < 0 || index >= m_frames.size())
        return;
    pushUndo();
    // Solo caen los píxeles: el orden, los nombres y las carpetas se quedan,
    // que es lo que permite animar manteniendo la misma estructura.
    for (Layer &layer : m_frames[index].layers)
        if (!layer.isFolder())
            layer.clear();
}

int Document::frameDuration(int index) const
{
    if (index < 0 || index >= m_frames.size())
        return 1;
    return m_frames[index].duration;
}

void Document::setFrameDuration(int index, int ticks)
{
    if (index < 0 || index >= m_frames.size())
        return;
    ticks = qMax(1, ticks);
    if (m_frames[index].duration == ticks)
        return;
    pushUndo();
    m_frames[index].duration = ticks;
}

void Document::setLoadedFrame(const QVector<Layer> &deck, int duration)
{
    capas() = deck;
    activo() = 0;
    m_frames[m_currentFrame].duration = qMax(1, duration);
}

void Document::appendLoadedFrame(const QVector<Layer> &deck, int duration)
{
    Frame frame;
    frame.layers = deck;
    frame.duration = qMax(1, duration);
    m_frames.append(std::move(frame));
    m_currentFrame = m_frames.size() - 1;
}

int Document::reparentOrphansAllFrames()
{
    int corregidas = 0;
    for (Frame &frame : m_frames)
        corregidas += reparentIn(frame.layers);
    return corregidas;
}

void Document::invertSelection()
{
    // Un flotante activo se restaura a su origen antes de invertir.
    cancelFloating();
    const QRegion all(0, 0, m_width, m_height);
    m_selection = m_hasSelection ? all.subtracted(m_selection) : all;
    m_hasSelection = !m_selection.isEmpty();
    m_selectionQuad = QPolygonF();
    m_selectionOutline = QPolygonF();
}

namespace {

QPolygonF rectQuadOf(const QRectF &r)
{
    return QPolygonF({
        r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft(),
    });
}

/// Cuadrilátero convexo, con las cuatro vueltas en el mismo sentido y ningún
/// lado por debajo del píxel. Es la cuenta que garantiza que el rectángulo de
/// origen se puede llevar a ese cuadrilátero sin que la transformación cruce la
/// línea del infinito: doblar una esquina sobre su vecina, o cruzar dos, da
/// matrices de perspectiva con los términos `m31`/`m32` en cientos y proyecciones
/// del contenido de millones de píxeles de lado.
bool cuadrilateroSano(const QPolygonF &c)
{
    qreal sentido = 0.0;
    for (int i = 0; i < 4; ++i) {
        const QPointF lado = c[(i + 1) % 4] - c[i];
        const QPointF siguiente = c[(i + 2) % 4] - c[(i + 1) % 4];
        const qreal largo = std::hypot(lado.x(), lado.y());
        if (!(largo >= 1.0))
            return false;               // lado corto, nulo o NaN
        const qreal vuelta = lado.x() * siguiente.y() - lado.y() * siguiente.x();
        // Menos de un píxel de vuelta es la esquina doblada sobre sí misma.
        if (qAbs(vuelta) < largo)
            return false;
        const qreal signo = vuelta > 0.0 ? 1.0 : -1.0;
        if (sentido == 0.0)
            sentido = signo;
        else if (signo != sentido)
            return false;               // cóncavo, o con lazo
    }
    return true;
}

} // namespace

QRectF Document::floatingBounds() const
{
    // Ocho veces el lado mayor del lienzo por cada lado. Es un margen con sitio
    // de sobra para tirar del contenido fuera del lienzo y devolverlo, y a la
    // vez un techo: lo que quepa aquí cabe en un `QRegion` y en un pintado sin
    // que nadie tenga que reservar memoria para un cuadrado de cien mil píxeles.
    const qreal margen = 8.0 * qMax(m_width, m_height);
    return QRectF(-margen, -margen, m_width + 2.0 * margen, m_height + 2.0 * margen);
}

bool Document::setFloatingQuad(const QPolygonF &quad)
{
    if (quad.size() != 4 || m_floatingOrigQuad.size() != 4 || !cuadrilateroSano(quad))
        return false;

    QTransform t;
    if (!QTransform::quadToQuad(m_floatingOrigQuad, quad, t))
        return false;
    // La prueba de fuego es la huella ya transformada: es lo que se convierte en
    // región de selección y lo que pinta el lienzo. Con la forma libre hay que
    // proyectar su contorno, que puede salir mucho más grande que el
    // cuadrilátero; con el rectángulo de siempre, la huella es el propio
    // cuadrilátero.
    const QPolygonF huella = m_floatingOutline.size() >= 3
                                 ? t.map(m_floatingOutline)
                                 : quad;
    if (!floatingBounds().contains(huella.boundingRect()))
        return false;

    m_floatingQuad = quad;
    return true;
}

QTransform Document::floatingTransform() const
{
    QTransform t;
    if (m_floatingOrigQuad.size() == 4 && m_floatingQuad.size() == 4)
        QTransform::quadToQuad(m_floatingOrigQuad, m_floatingQuad, t);
    return t;
}

QPolygonF Document::floatingCurrentOutline() const
{
    const QTransform t = floatingTransform();
    if (m_floatingOutline.size() >= 3)
        return t.map(m_floatingOutline);
    return t.map(m_floatingOrigQuad);
}

bool Document::beginFloating()
{
    Layer *layer = activeLayer();
    if (!layer || layer->locked() || layer->alphaLocked() || !m_hasSelection)
        return false;

    // La selección está en coordenadas de documento. Los píxeles viven en la
    // imagen de la capa, que puede estar desplazada (herramienta Mover).
    const QPoint layerOff = layer->offset();

    const QPolygonF outline = m_selectionOutline;
    const bool freeform = outline.size() >= 3;
    const QRectF bounds = QRectF(m_selection.boundingRect());
    const QPolygonF mask = freeform ? outline : rectQuadOf(bounds);

    // Limitar al área real de la capa en coords de documento.
    const QRectF layerDocRect(QPointF(layerOff), QSizeF(layer->image().size()));
    const QRectF origRect = mask.boundingRect().intersected(layerDocRect);
    if (origRect.width() < 1.0 || origRect.height() < 1.0)
        return false;

    const QPolygon origPoly = mask.toPolygon();
    // Misma máscara en coords de la imagen de capa.
    QPolygon layerPoly = origPoly;
    layerPoly.translate(-layerOff);

    // El corte es la primera mutación de la transformación: el undo tiene
    // que devolver el contenido a su sitio, así que el snapshot se empuja
    // aquí y no al confirmar.
    pushUndo();
    m_floatingUndoMark = m_undoStack.size();

    // Contenido flotante (en coords de documento): solo píxeles dentro de la máscara.
    m_floatingImage = QImage(origRect.size().toSize(), QImage::Format_ARGB32_Premultiplied);
    m_floatingImage.fill(Qt::transparent);
    {
        QPainter p(&m_floatingImage);
        QRegion clip = QRegion(origPoly);
        clip.translate(-origRect.topLeft().toPoint());
        p.setClipRegion(clip);
        // Leer desde la imagen de capa (coords de capa).
        const QPoint srcTopLeft = (origRect.topLeft() - QPointF(layerOff)).toPoint();
        p.drawImage(QPoint(0, 0), layer->image(), QRect(srcTopLeft, origRect.size().toSize()));
        p.end();
    }

    // Cortar el contenido de la capa (coords de capa).
    {
        QPainter p(&layer->image());
        p.setCompositionMode(QPainter::CompositionMode_Clear);
        p.setClipRegion(QRegion(layerPoly));
        p.fillRect(layer->image().rect(), Qt::transparent);
        p.end();
    }

    m_floatingOrigRect = origRect;
    m_floatingOrigQuad = rectQuadOf(origRect);
    m_floatingQuad = m_floatingOrigQuad;
    m_floatingOutline = freeform ? outline : QPolygonF();
    m_hasFloating = true;
    return true;
}

void Document::commitFloating()
{
    Layer *layer = activeLayer();
    if (!layer || !m_hasFloating)
        return;

    {
        QPainter p(&layer->image());
        // El flotante está en coords de documento; la imagen de capa puede
        // estar desplazada. Convertimos doc->capa antes de aplicar la transform.
        QTransform t;
        t.translate(-layer->offset().x(), -layer->offset().y());
        t *= floatingTransform();
        p.setTransform(t, false);
        p.drawImage(m_floatingOrigRect.topLeft(), m_floatingImage);
        p.end();
    }

    m_hasFloating = false;
    m_floatingUndoMark = -1;
    m_floatingImage = QImage();
    m_floatingOrigRect = QRectF();
    m_floatingOrigQuad = QPolygonF();
    m_floatingQuad = QPolygonF();
    m_floatingOutline = QPolygonF();
}

void Document::cancelFloating()
{
    Layer *layer = activeLayer();
    if (!layer || !m_hasFloating)
        return;

    // Restaurar el contenido original: el flotante vuelve a su corte exacto
    // (misma máscara), reconstruyendo el estado previo píxel a píxel.
    {
        QPainter p(&layer->image());
        if (m_floatingOutline.size() >= 3) {
            QPolygonF layerOutline = m_floatingOutline;
            layerOutline.translate(-layer->offset());
            p.setClipRegion(QRegion(layerOutline.toPolygon()));
        }
        const QPoint dst = (m_floatingOrigRect.topLeft() - QPointF(layer->offset())).toPoint();
        p.drawImage(dst, m_floatingImage);
        p.end();
    }

    // El snapshot de beginFloating coincide con el estado restaurado; si
    // nadie empujó undo durante la transformación, se quita para no dejar
    // un Ctrl+Z vacío.
    if (m_floatingUndoMark == m_undoStack.size())
        m_undoStack.removeLast();

    m_hasFloating = false;
    m_floatingUndoMark = -1;
    m_floatingImage = QImage();
    m_floatingOrigRect = QRectF();
    m_floatingOrigQuad = QPolygonF();
    m_floatingQuad = QPolygonF();
    m_floatingOutline = QPolygonF();
}

void Document::setActiveLayer(int index)
{
    if (index < 0 || index >= capas().size())
        return;
    // Una carpeta no se puede pintar ni editar: si llega, se toma la primera
    // capa de píxel que haya por debajo.
    if (capas()[index].isFolder()) {
        while (index >= 0 && capas()[index].isFolder())
            --index;
        if (index < 0)
            return;
    }
    activo() = index;
}

int Document::rasterLayerCount() const
{
    int n = 0;
    for (const Layer &layer : capas())
        if (!layer.isFolder())
            ++n;
    return n;
}

Layer *Document::activeLayer()
{
    return layerAt(activo());
}

const Layer *Document::activeLayer() const
{
    return layerAt(activo());
}

Layer *Document::layerAt(int index)
{
    if (index < 0 || index >= capas().size())
        return nullptr;
    return &capas()[index];
}

const Layer *Document::layerAt(int index) const
{
    if (index < 0 || index >= capas().size())
        return nullptr;
    return &capas()[index];
}

int Document::layerIndexIn(const QVector<Layer> &deck, qint64 id)
{
    if (id == 0)
        return -1;
    for (int i = 0; i < deck.size(); ++i)
        if (deck[i].id() == id)
            return i;
    return -1;
}

int Document::layerIndexById(qint64 id) const
{
    return layerIndexIn(capas(), id);
}

int Document::blockEndIn(const QVector<Layer> &deck, int index)
{
    if (index < 0 || index >= deck.size())
        return index;
    if (!deck[index].isFolder())
        return index + 1;
    // Una carpeta cierra cuando aparece la primera entrada que no es hija suya;
    // los bloques anidados se saltan enteros.
    const qint64 id = deck[index].id();
    int i = index + 1;
    while (i < deck.size()) {
        if (deck[i].isFolder())
            i = blockEndIn(deck, i);
        else if (deck[i].parentId() == id)
            ++i;
        else
            break;
    }
    return i;
}

int Document::blockEnd(int index) const
{
    return blockEndIn(capas(), index);
}

bool Document::effectivelyVisibleIn(const QVector<Layer> &deck, int index)
{
    if (index < 0 || index >= deck.size())
        return false;
    if (!deck[index].visible())
        return false;
    qint64 parent = deck[index].parentId();
    while (parent != 0) {
        const int i = layerIndexIn(deck, parent);
        if (i < 0)
            break;
        if (!deck[i].visible())
            return false;
        parent = deck[i].parentId();
    }
    return true;
}

bool Document::effectivelyVisible(int index) const
{
    return effectivelyVisibleIn(capas(), index);
}

bool Document::isDescendantOrSelf(int index, qint64 parent) const
{
    if (index < 0 || index >= capas().size())
        return false;
    const qint64 propio = capas()[index].id();
    qint64 actual = parent;
    while (actual != 0) {
        if (actual == propio)
            return true;
        const int i = layerIndexById(actual);
        if (i < 0)
            return false;
        actual = capas()[i].parentId();
    }
    return false;
}

int Document::insertionIndexFor(qint64 parent) const
{
    if (parent == 0)
        return capas().size();
    const int i = layerIndexById(parent);
    if (i < 0)
        return capas().size();
    return blockEnd(i);
}

namespace {

/// El padre que le toca a algo que se inserta en `at`: la carpeta de delante,
/// o si delante hay una capa normal, la carpeta donde está esa capa.
qint64 parentAfterInserting(const QVector<Layer> &layers, int at)
{
    if (at <= 0)
        return 0;
    const Layer &prev = layers[at - 1];
    return prev.isFolder() ? prev.id() : prev.parentId();
}

} // namespace

void Document::addLayer(const QString &name, qint64 parent)
{
    if (parent != 0 && layerIndexById(parent) < 0)
        parent = 0;
    pushUndo();
    Layer layer(m_width, m_height, name);
    layer.setId(nextLayerId());
    layer.setParentId(parent);
    const int at = insertionIndexFor(parent);
    capas().insert(at, std::move(layer));
    activo() = at;
}

void Document::addFolder(const QString &name, qint64 parent)
{
    if (parent != 0 && layerIndexById(parent) < 0)
        return;
    pushUndo();
    Layer folder = Layer::folder(name);
    folder.setId(nextLayerId());
    folder.setParentId(parent);
    const int at = insertionIndexFor(parent);
    if (activo() >= at)
        ++activo();
    capas().insert(at, std::move(folder));
}

void Document::addLayerWithImage(const QString &name, const QImage &image, const QPoint &offset,
                                 qint64 parent)
{
    if (parent != 0 && layerIndexById(parent) < 0)
        parent = 0;
    pushUndo();
    const QImage converted = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    // La capa ocupa el lienzo completo y la imagen se coloca en `offset`.
    // Así las coordenadas de documento y de capa coinciden (offset 0) y se puede
    // pintar fuera de la imagen pegada/importada sin sorpresas.
    Layer layer(m_width, m_height, name);
    QPainter p(&layer.image());
    p.drawImage(offset, converted);
    p.end();
    layer.setOffset(QPoint(0, 0));
    layer.setId(nextLayerId());
    layer.setParentId(parent);
    const int at = insertionIndexFor(parent);
    capas().insert(at, std::move(layer));
    activo() = at;
}

void Document::removeLayer(int index)
{
    if (index < 0 || index >= capas().size())
        return;

    if (capas()[index].isFolder()) {
        // Se quita el contenedor, no el dibujo: los hijos directos suben a la
        // carpeta donde estaba ella.
        const qint64 padre = capas()[index].parentId();
        const qint64 id = capas()[index].id();
        const int end = blockEnd(index);
        pushUndo();
        for (int i = index + 1; i < end; ++i)
            if (capas()[i].parentId() == id)
                capas()[i].setParentId(padre);
        capas().removeAt(index);
        if (activo() > index)
            --activo();
        activo() = qBound(0, activo(), capas().size() - 1);
        return;
    }

    if (rasterLayerCount() <= 1)
        return;                     // la última capa de píxel se queda
    const qint64 activoId = capas()[activo()].id();
    pushUndo();
    capas().removeAt(index);
    const int nuevo = layerIndexById(activoId);
    activo() = nuevo >= 0
                        ? nuevo
                        : qBound(0, index < activo() ? activo() - 1 : activo(),
                                 capas().size() - 1);
}

void Document::duplicateLayer(int index)
{
    if (index < 0 || index >= capas().size())
        return;
    pushUndo();

    const int end = blockEnd(index);
    const qint64 padreOriginal = capas()[index].parentId();
    QVector<Layer> bloque = capas().mid(index, end - index);
    QHash<qint64, qint64> ids;
    for (int i = 0; i < bloque.size(); ++i) {
        Layer &copy = bloque[i];
        const qint64 viejo = copy.id();
        const qint64 nuevo = nextLayerId();
        ids.insert(viejo, nuevo);
        copy.setId(nuevo);
        copy.setParentId(ids.value(copy.parentId(), copy.parentId()));
        if (i == 0)
            copy.setName(copy.name() + QStringLiteral(" copia"));
    }
    // El duplicado va justo encima del original y en la misma carpeta.
    bloque.first().setParentId(padreOriginal);

    int insertado = end;
    int primerRaster = -1;
    for (Layer &copy : bloque) {
        capas().insert(insertado, std::move(copy));
        if (primerRaster < 0 && !capas()[insertado].isFolder())
            primerRaster = insertado;
        ++insertado;
    }
    if (primerRaster >= 0)
        activo() = primerRaster;
    else if (activo() >= end)
        activo() += bloque.size();
    else
        activo() = qBound(0, activo(), capas().size() - 1);
}

void Document::moveLayer(int fromIndex, int toIndex)
{
    if (fromIndex < 0 || fromIndex >= capas().size())
        return;
    const int end = blockEnd(fromIndex);
    const int k = end - fromIndex;
    // Subir una carpeta un hueco no tiene sentido: se la pasa por encima al
    // bloque de al lado.
    if (toIndex > fromIndex)
        toIndex = qMax(toIndex, end);
    toIndex = qBound(0, toIndex, capas().size());
    if (toIndex == fromIndex)
        return;

    pushUndo();
    const qint64 activoId = capas()[activo()].id();
    QVector<Layer> bloque = capas().mid(fromIndex, k);
    capas().remove(fromIndex, k);

    int at = (toIndex > fromIndex) ? toIndex - k : toIndex;
    at = qBound(0, at, capas().size());
    // La cabecera del bloque cambia de padre; lo que va dentro se mueve con ella.
    bloque.first().setParentId(parentAfterInserting(capas(), at));
    for (int i = 0; i < bloque.size(); ++i)
        capas().insert(at + i, std::move(bloque[i]));

    const int nuevo = layerIndexById(activoId);
    if (nuevo >= 0)
        activo() = nuevo;
    else
        activo() = qBound(0, activo(), capas().size() - 1);
}

void Document::setLayerParent(int index, qint64 parent)
{
    if (index < 0 || index >= capas().size())
        return;
    if (parent != 0) {
        const int pi = layerIndexById(parent);
        if (pi < 0 || !capas()[pi].isFolder())
            return;
        // Una carpeta no puede meterse dentro de sí misma ni dentro de una
        // hija suya: el mazo dejaría de ser un árbol.
        if (isDescendantOrSelf(index, parent))
            return;
    }

    const int end = blockEnd(index);
    if (capas()[index].parentId() == parent && end == insertionIndexFor(parent))
        return;                     // ya está ahí

    pushUndo();
    const qint64 activoId = capas()[activo()].id();
    QVector<Layer> bloque = capas().mid(index, end - index);
    capas().remove(index, end - index);

    // Con el bloque fuera, el final del destino se calcula sobre el mazo corto.
    const int at = insertionIndexFor(parent);
    bloque.first().setParentId(parent);
    for (int i = 0; i < bloque.size(); ++i)
        capas().insert(at + i, std::move(bloque[i]));

    const int nuevo = layerIndexById(activoId);
    if (nuevo >= 0)
        activo() = nuevo;
    else
        activo() = qBound(0, activo(), capas().size() - 1);
}

void Document::mergeDown(int index)
{
    if (index <= 0 || index >= capas().size())
        return;
    if (capas()[index].isFolder())
        return;
    // Debajo tiene que haber una capa de píxel. Si hay la cabecera de una
    // carpeta, la carpeta está vacía y no hay donde hornear nada.
    const int destino = index - 1;
    if (capas()[destino].isFolder())
        return;

    if (!capas()[index].visible()) {
        removeLayer(index);         // oculta: no aporta píxeles, solo se quita
        return;
    }

    pushUndo();
    const Layer superior = capas()[index];
    Layer &inferior = capas()[destino];
    // El resultado es del tamaño del lienzo y con el desplazamiento a cero: las
    // dos capas entran dibujadas en su sitio, así la fundida se ve igual.
    QImage fundida(m_width, m_height, QImage::Format_ARGB32_Premultiplied);
    fundida.fill(Qt::transparent);
    {
        QPainter p(&fundida);
        p.drawImage(inferior.offset(), inferior.image());
        p.setOpacity(superior.opacity());
        p.drawImage(superior.offset(), superior.image());
        p.end();
    }
    inferior.image() = fundida;
    inferior.setOffset(QPoint());
    // La capa de abajo pierde la suya si estaba en Normal: si la que se funde
    // traía un modo raro, ese modo es lo que se estaba viendo.
    if (inferior.blendMode() == BlendMode::Normal && superior.blendMode() != BlendMode::Normal)
        inferior.setBlendMode(superior.blendMode());

    capas().removeAt(index);
    activo() = qBound(0, destino, capas().size() - 1);
}

void Document::applyLayerOrder(const QVector<Layer> &nuevoOrden)
{
    if (nuevoOrden.size() != capas().size())
        return;

    pushUndo();
    const qint64 activoId = capas()[activo()].id();
    capas() = nuevoOrden;
    reparentOrphans();
    const int nuevo = layerIndexById(activoId);
    if (nuevo >= 0)
        activo() = nuevo;
    else
        activo() = qBound(0, activo(), capas().size() - 1);
}

int Document::reparentIn(QVector<Layer> &deck)
{
    // Para que una entrada sea hija de otra, la carpeta tiene que estar delante
    // en el mazo: así la cadena de padres siempre sube y no hay ciclos.
    int corregidas = 0;
    for (int i = 0; i < deck.size(); ++i) {
        const qint64 padre = deck[i].parentId();
        if (padre == 0)
            continue;
        const int p = layerIndexIn(deck, padre);
        if (p < 0 || p >= i || !deck[p].isFolder()) {
            deck[i].setParentId(0);
            ++corregidas;
        }
    }
    return corregidas;
}

int Document::reparentOrphans()
{
    return reparentIn(capas());
}

QImage Document::compositeImage() const
{
    QImage result(m_width, m_height, QImage::Format_ARGB32_Premultiplied);
    result.fill(m_backgroundColor);

    QPainter p(&result);
    paintRange(p, capas(), 0, capas().size());

    // Contenido flotante: se compone encima de todo en su colocación actual.
    if (m_hasFloating) {
        p.setTransform(floatingTransform(), false);
        p.drawImage(m_floatingOrigRect.topLeft(), m_floatingImage);
        p.setTransform(QTransform());
    }
    p.end();
    return result;
}

QImage Document::compositeFrame(int index) const
{
    if (index < 0 || index >= m_frames.size())
        return QImage();

    // Sin fondo y sin flotante: es la pintura del fotograma tal cual, que es lo
    // que quiere ver quien compone una miniatura. Con el índice actual daría el
    // mismo mazo, pero el lienzo va con el fondo puesto y el recorte encima.
    QImage result(m_width, m_height, QImage::Format_ARGB32_Premultiplied);
    result.fill(Qt::transparent);
    QPainter p(&result);
    paintRange(p, m_frames[index].layers, 0, m_frames[index].layers.size());
    p.end();
    return result;
}

QImage Document::exportedFrame(int index) const
{
    if (index < 0 || index >= m_frames.size())
        return QImage();

    QImage result(m_width, m_height, QImage::Format_ARGB32_Premultiplied);
    result.fill(m_backgroundColor);
    QPainter p(&result);
    p.drawImage(0, 0, compositeFrame(index));
    p.end();
    return result;
}

namespace {

QPainter::CompositionMode compositionOf(BlendMode mode)
{
    switch (mode) {
    case BlendMode::Multiply:
        return QPainter::CompositionMode_Multiply;
    case BlendMode::Screen:
        return QPainter::CompositionMode_Screen;
    case BlendMode::Add:
        return QPainter::CompositionMode_Plus;
    case BlendMode::Subtract:
        return QPainter::CompositionMode_Difference;
    case BlendMode::Overlay:
        return QPainter::CompositionMode_Overlay;
    default:
        return QPainter::CompositionMode_SourceOver;
    }
}

} // namespace

void Document::paintRange(QPainter &p, const QVector<Layer> &deck, int from, int to) const
{
    int i = from;
    while (i < to) {
        const Layer &entry = deck[i];
        if (!entry.isFolder()) {
            if (entry.opacity() > 0.0 && effectivelyVisibleIn(deck, i)) {
                if (entry.clipped()) {
                    QImage mask(m_width, m_height, QImage::Format_ARGB32_Premultiplied);
                    mask.fill(Qt::transparent);
                    for (int b = i - 1; b >= from; --b) {
                        const Layer &below = deck[b];
                        if (below.isFolder())
                            continue;
                        QPainter mp(&mask);
                        mp.setOpacity(below.opacity());
                        mp.drawImage(below.offset(), below.image());
                        mp.end();
                        break;
                    }

                    QImage tmp(m_width, m_height, QImage::Format_ARGB32_Premultiplied);
                    tmp.fill(Qt::transparent);
                    {
                        QPainter tp(&tmp);
                        tp.drawImage(entry.offset(), entry.image());
                        tp.setCompositionMode(QPainter::CompositionMode_DestinationIn);
                        tp.drawImage(0, 0, mask);
                        tp.end();
                    }
                    p.setOpacity(entry.opacity());
                    p.setCompositionMode(compositionOf(entry.blendMode()));
                    p.drawImage(0, 0, tmp);
                    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
                    p.setOpacity(1.0);
                } else {
                    p.setOpacity(entry.opacity());
                    p.setCompositionMode(compositionOf(entry.blendMode()));
                    p.drawImage(entry.offset(), entry.image());
                    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
                    p.setOpacity(1.0);
                }
            }
            ++i;
            continue;
        }

        const int end = qMin(blockEndIn(deck, i), to);
        if (!entry.visible() || entry.opacity() <= 0.0) {
            i = end;                // carpeta oculta o a cero: no se pinta el bloque
            continue;
        }
        if (entry.passThrough()) {
            // Sin opacidad ni modo propios: da igual que la carpeta exista, los
            // hijos entran uno encima de otro. Así se comporta Krita con los
            // grupos recién creados y el aplanado no cambia nada.
            paintRange(p, deck, i + 1, end);
            i = end;
            continue;
        }
        // El bloque se compone aparte, con su propio fondo transparente, y
        // después entra en el lienzo como si fuera una capa más.
        QImage buffer(m_width, m_height, QImage::Format_ARGB32_Premultiplied);
        buffer.fill(Qt::transparent);
        {
            QPainter bp(&buffer);
            paintRange(bp, deck, i + 1, end);
            bp.end();
        }
        if (entry.clipped()) {
            QImage *dest = static_cast<QImage *>(p.device());
            QPainter mp(&buffer);
            mp.setCompositionMode(QPainter::CompositionMode_DestinationIn);
            mp.drawImage(0, 0, *dest);
            mp.end();
        }
        p.setOpacity(entry.opacity());
        p.setCompositionMode(compositionOf(entry.blendMode()));
        p.drawImage(0, 0, buffer);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        p.setOpacity(1.0);
        i = end;
    }
}

QRectF Document::contentBounds() const
{
    QRectF content;
    for (int idx = 0; idx < capas().size(); ++idx) {
        const Layer &layer = capas()[idx];
        if (layer.isFolder() || !effectivelyVisible(idx) || layer.opacity() <= 0.0)
            continue;
        const QImage &img = layer.image();
        const uchar *bits = img.bits();
        const int w = img.width();
        const int h = img.height();

        int minX = w, minY = h, maxX = -1, maxY = -1;
        // Escanear en orden de memoria: recorremos filas y columnas.
        for (int y = 0; y < h; ++y) {
            const QRgb *row = reinterpret_cast<const QRgb *>(bits + y * img.bytesPerLine());
            for (int x = 0; x < w; ++x) {
                if (qAlpha(row[x]) > 0) {
                    if (x < minX) minX = x;
                    if (x > maxX) maxX = x;
                    if (y < minY) minY = y;
                    if (y > maxY) maxY = y;
                }
            }
        }
        if (maxX >= 0) {
            const QRectF layerRect = QRectF(QPointF(minX, minY), QPointF(maxX + 1, maxY + 1));
            content = content.isEmpty() ? layerRect : content.united(layerRect);
        }
    }

    // Unir con la página completa (así exportar algo vacío da la página).
    if (content.isEmpty())
        content = QRectF(QPointF(0, 0), QSizeF(m_width, m_height));
    return content;
}

Document::UndoState Document::snapshot() const
{
    UndoState state;
    // Copia somera de los fotogramas: QImage y QString comparten los datos
    // hasta que alguien escribe dentro, así que guardar el mazo entero no
    // cuesta más que un puñado de punteros. Con varios fotogramas el historial
    // lleva todos: deshacer una edición no puede borrar el resto de la
    // animación.
    state.frames = m_frames;
    state.currentFrame = m_currentFrame;
    // Los vectores, en cambio, hay que despegarlos de verdad: comparten el
    // array hasta que alguien escribe en él, y `capas()[i]` escribe. Mientras
    // el historial apuntara al mismo array que el documento vivo, la herramienta
    // que pintaba lo hacía también sobre su propio pasado y deshacer no
    // encontraba nada que deshacer. Los píxeles siguen compartidos, que esos ya
    // los despega el pintado cuando llegan.
    state.frames.detach();
    for (Frame &frame : state.frames)
        frame.layers.detach();
    return state;
}

void Document::pushUndo()
{
    m_undoStack.append(snapshot());
    while (m_undoStack.size() > kMaxUndoDepth)
        m_undoStack.removeFirst();
    // Nueva acción descarta el redo.
    m_redoStack.clear();
}

void Document::undo()
{
    if (m_undoStack.isEmpty())
        return;

    m_redoStack.append(snapshot());
    const UndoState prev = m_undoStack.takeLast();
    m_frames = prev.frames;
    m_currentFrame = qBound(0, prev.currentFrame, m_frames.size() - 1);
    activo() = qBound(0, activo(), capas().size() - 1);
}

void Document::redo()
{
    if (m_redoStack.isEmpty())
        return;

    m_undoStack.append(snapshot());
    const UndoState next = m_redoStack.takeLast();
    m_frames = next.frames;
    m_currentFrame = qBound(0, next.currentFrame, m_frames.size() - 1);
    activo() = qBound(0, activo(), capas().size() - 1);
}

} // namespace nsp
