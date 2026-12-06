#include "io/ProjectIO.h"

#include "core/Document.h"
#include "io/ZipArchive.h"

#include <QBitmap>
#include <QBuffer>
#include <QByteArray>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QPainter>

#include <functional>

namespace nsp {

namespace {

const QLatin1String Magic("NSPAINT");
/// 1 = JSON con las capas en base64; 2 = ZIP con project.json y un PNG por capa;
/// 3 = lo mismo del 2, pero con los mazos repartidos en fotogramas. Un proyecto
/// de un solo fotograma se sigue escribiendo como el 2, que es idéntico.
constexpr int kVersion = 2;
constexpr int kAnimatedVersion = 3;
constexpr int kFirstZipVersion = 2;
/// Lo más nuevo que se atreve a abrir este lector. Un archivo del futuro puede
/// tener claves que aquí se pierdan: mejor decirlo que reescribirlo mal.
constexpr int kVersionLegible = 3;

/// Los bytes del PNG de una capa, tal como viajan en el archivo.
QByteArray imageToPng(const QImage &image)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}

QByteArray imageToBase64(const QImage &image)
{
    return imageToPng(image).toBase64();
}

QImage pngFromBytes(const QByteArray &bytes)
{
    QImage image;
    image.loadFromData(bytes, "PNG");
    return image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage imageFromBase64(const QByteArray &data)
{
    return pngFromBytes(QByteArray::fromBase64(data));
}

int blendModeToInt(BlendMode mode)
{
    return int(mode);
}

BlendMode blendModeFromInt(int value)
{
    if (value < 0 || value > int(BlendMode::Overlay))
        return BlendMode::Normal;
    return BlendMode(value);
}

/// Nombre dentro del archivo del PNG de la capa `index`.
QString imageEntry(int index)
{
    return QStringLiteral("images/%1.png").arg(index);
}

/// Entrada del ZIP con la descripción del proyecto.
QString projectEntry()
{
    return QStringLiteral("project.json");
}

/// Los bytes de la imagen de una capa. Cada formato tiene su proveedor: el
/// base64 de la v1 está dentro del propio objeto de la capa; en la v2 es una
/// entrada del ZIP nombrada por el índice.
using ImageFetcher = std::function<QByteArray(const QJsonObject &layerObj, int index)>;

QJsonObject layerToJson(const Layer &layer, int index, int version)
{
    QJsonObject layerObj;
    layerObj.insert(QStringLiteral("name"), layer.name());
    layerObj.insert(QStringLiteral("opacity"), layer.opacity());
    layerObj.insert(QStringLiteral("visible"), layer.visible());
    layerObj.insert(QStringLiteral("blendMode"), blendModeToInt(layer.blendMode()));
    layerObj.insert(QStringLiteral("locked"), layer.locked());
    if (layer.alphaLocked())
        layerObj.insert(QStringLiteral("alphaLocked"), true);
    if (layer.clipped())
        layerObj.insert(QStringLiteral("clipped"), true);
    const QPoint off = layer.offset();
    layerObj.insert(QStringLiteral("offset"), QJsonArray({ off.x(), off.y() }));
    // La carpeta se describe con su identificador y el de quien la contiene; la
    // lista de capas del documento es el árbol ya aplanado, así que con el
    // parent y el orden de las entradas el árbol se reconstruye solo.
    layerObj.insert(QStringLiteral("id"), double(layer.id()));
    if (layer.parentId() != 0)
        layerObj.insert(QStringLiteral("parent"), double(layer.parentId()));
    if (layer.isFolder())
        layerObj.insert(QStringLiteral("folder"), true);
    if (layer.tag().isValid())
        layerObj.insert(QStringLiteral("tag"), layer.tag().name(QColor::HexArgb));

    if (layer.isFolder())
        return layerObj;            // una carpeta no tiene píxeles que guardar
    if (version >= kFirstZipVersion)
        layerObj.insert(QStringLiteral("image"), imageEntry(index));
    else
        layerObj.insert(QStringLiteral("data"),
                        QString::fromLatin1(imageToBase64(layer.image())));
    return layerObj;
}

/// Arma un mazo a partir de su array de capas.
///
/// `entrada` es el puesto que ocupa la primera capa del mazo en la numeración
/// de las imágenes del archivo. En la v2 y en la v1 hay un solo mazo y
/// coincide con el índice de la capa, que es como siempre se llamaron los PNG;
/// en la v3 la cuenta sigue corriendo fotograma tras fotograma, porque dos
/// capas de momentos distintos repiten id y no pueden escribir en el mismo
/// archivo.
struct DeckReader {
    Document &document;
    const ImageFetcher &fetch;
    int width;
    int height;
    QString *error;
    qint64 idMaxima = 0;
    int entrada = 0;

    QVector<Layer> deckFromJson(const QJsonArray &layers)
    {
        QVector<Layer> deck;
        for (int i = 0; i < layers.size(); ++i) {
            const QJsonObject layerObj = layers[i].toObject();
            const bool folder = layerObj.value(QStringLiteral("folder")).toBool(false);
            const QString name = layerObj.value(QStringLiteral("name")).toString(QStringLiteral("Capa"));
            Layer layer = folder ? Layer::folder(name)
                                 : Layer(width, height, name);
            if (const qint64 guardado = qint64(layerObj.value(QStringLiteral("id")).toDouble());
                guardado > 0) {
                layer.setId(guardado);
                idMaxima = qMax(idMaxima, guardado);
            } else {
                layer.setId(document.nextLayerId());   // un .nsp viejo no traía ids
            }
            layer.setParentId(qint64(layerObj.value(QStringLiteral("parent")).toDouble()));
            layer.setOpacity(layerObj.value(QStringLiteral("opacity")).toDouble(1.0));
            layer.setVisible(layerObj.value(QStringLiteral("visible")).toBool(true));
            layer.setBlendMode(blendModeFromInt(layerObj.value(QStringLiteral("blendMode")).toInt()));
            layer.setLocked(layerObj.value(QStringLiteral("locked")).toBool(false));
            layer.setAlphaLocked(layerObj.value(QStringLiteral("alphaLocked")).toBool(false));
            layer.setClipped(layerObj.value(QStringLiteral("clipped")).toBool(false));
            layer.setTag(QColor(layerObj.value(QStringLiteral("tag")).toString()));

            const QJsonArray off = layerObj.value(QStringLiteral("offset")).toArray();
            if (off.size() == 2)
                layer.setOffset(QPoint(off[0].toInt(), off[1].toInt()));

            // El buffer puede ser más pequeño que el canvas (capas pegadas o
            // importadas); se acepta tal cual y el offset lo coloca.
            if (!folder) {
                const QByteArray bytes = fetch(layerObj, entrada + i);
                if (!bytes.isEmpty()) {
                    const QImage img = pngFromBytes(bytes);
                    if (!img.isNull())
                        layer.image() = img;
                    else if (error)
                        *error = QStringLiteral("Aviso: la capa \"%1\" está dañada y se cargó vacía.\n%2")
                                     .arg(layer.name(), *error);
                }
            }

            deck.push_back(layer);
        }
        entrada += layers.size();
        return deck;
    }
};

/// Rellena `document` a partir de un `project.json` (o del JSON raíz de la v1).
/// `fetch` saca los bytes del PNG de cada capa, que es lo único que cambia de
/// un formato al otro.
bool documentFromJson(Document &document, const QJsonObject &root,
                      const ImageFetcher &fetch, QString *error)
{
    const int width = root.value(QStringLiteral("width")).toInt();
    const int height = root.value(QStringLiteral("height")).toInt();
    if (width <= 0 || height <= 0) {
        if (error)
            *error = QStringLiteral("Dimensiones del documento inválidas.");
        return false;
    }

    document = Document(width, height,
                        root.value(QStringLiteral("name")).toString(QStringLiteral("Sin título")));
    document.setBackgroundColor(QColor(root.value(QStringLiteral("background")).toString()));

    DeckReader lector{document, fetch, width, height, error};

    // Un archivo sin "frames" es de un solo fotograma: el mazo de la raíz va a
    // parar al fotograma con el que ya nace el documento.
    const QJsonArray frames = root.value(QStringLiteral("frames")).toArray();
    if (frames.isEmpty()) {
        document.setLoadedFrame(
            lector.deckFromJson(root.value(QStringLiteral("layers")).toArray()));
    } else {
        for (int f = 0; f < frames.size(); ++f) {
            const QJsonObject frameObj = frames[f].toObject();
            const int duration = frameObj.value(QStringLiteral("duration")).toInt(1);
            const QJsonArray layers = frameObj.value(QStringLiteral("layers")).toArray();
            QVector<Layer> deck = lector.deckFromJson(layers);
            if (f == 0)
                document.setLoadedFrame(deck, duration);
            else
                document.appendLoadedFrame(deck, duration);
            if (!deck.isEmpty())
                document.setActiveLayer(frameObj.value(QStringLiteral("activeLayer")).toInt());
        }
    }

    // El contador de ids tiene que quedar por encima de lo que traía el archivo
    // o las capas nuevas repetirían identificador.
    document.reserveId(lector.idMaxima);
    // Un parent que no es una carpeta de delante dejaría la capa sin fila en la
    // lista de capas: se suelta en la raíz. En todos los fotogramas, que el
    // archivo puede traer más de uno.
    document.reparentOrphansAllFrames();

    // Primero el fotograma que estaba en pantalla y luego su capa activa: la
    // clave de la raíz habla del que se guardó, no del primero.
    document.setCurrentFrame(root.value(QStringLiteral("currentFrame")).toInt());

    if (document.layers().isEmpty())
        document.addLayer(QStringLiteral("Capa 1"));
    document.setActiveLayer(qBound(0, root.value(QStringLiteral("activeLayer")).toInt(),
                                   document.layers().size() - 1));

    const QJsonArray sel = root.value(QStringLiteral("selection")).toArray();
    if (sel.size() == 4) {
        document.setSelection(
            QRegion(QRect(sel[0].toInt(), sel[1].toInt(), sel[2].toInt(), sel[3].toInt())));
    } else {
        const QJsonArray bounds = root.value(QStringLiteral("selectionBounds")).toArray();
        const QString maskData = root.value(QStringLiteral("selectionMask")).toString();
        if (bounds.size() == 4 && !maskData.isEmpty()) {
            const QImage mask = imageFromBase64(maskData.toLatin1());
            const QRect b(bounds[0].toInt(), bounds[1].toInt(),
                          bounds[2].toInt(), bounds[3].toInt());
            if (!mask.isNull()) {
                QRegion region(QBitmap::fromImage(
                    mask.convertToFormat(QImage::Format_Mono), Qt::ThresholdDither));
                region.translate(b.topLeft());
                if (!region.isEmpty())
                    document.setSelection(region);
            }
        }
    }

    // El documento que acaba de nacer ya trae una foto en el historial: la del
    // constructor con el lienzo vacío. Al volver atrás desde un proyecto recién
    // abierto no debe quedar un mazo en blanco, sino nada que deshacer.
    document.clearUndoHistory();
    return true;
}

/// Raíz del JSON común a las versiones: solo la selección irregular, que
/// viaja en base64 incluso en el ZIP (es un mapa monocromo pequeño).
QJsonObject jsonHead(const Document &document, int version)
{
    QJsonObject root;
    root.insert(QStringLiteral("magic"), Magic);
    root.insert(QStringLiteral("version"), version);
    root.insert(QStringLiteral("width"), document.width());
    root.insert(QStringLiteral("height"), document.height());
    root.insert(QStringLiteral("name"), document.name());
    root.insert(QStringLiteral("background"), document.backgroundColor().name(QColor::HexArgb));
    root.insert(QStringLiteral("activeLayer"), document.activeLayerIndex());
    // La capa activa de la raíz es la del fotograma que se ve, así que hace
    // falta saber cuál era; sin fotogramas la clave no aparece y el archivo
    // queda byte a byte como el de la v2.
    if (document.frameCount() > 1)
        root.insert(QStringLiteral("currentFrame"), document.currentFrameIndex());

    if (document.hasSelection()) {
        const QRegion sel = document.selection();
        if (document.selectionIsRect()) {
            const QRect r = sel.boundingRect();
            root.insert(QStringLiteral("selection"),
                        QJsonArray({ r.x(), r.y(), r.width(), r.height() }));
        } else {
            // Selección no rectangular: guardar máscara monocroma + bounds.
            const QRect b = sel.boundingRect();
            QBitmap bitmap(b.size());
            bitmap.fill(Qt::color0);
            QPainter p(&bitmap);
            p.setPen(Qt::color1);
            p.setBrush(Qt::color1);
            for (const QRect &r : sel)
                p.drawRect(r.translated(-b.topLeft()));
            p.end();
            root.insert(QStringLiteral("selectionBounds"),
                        QJsonArray({ b.x(), b.y(), b.width(), b.height() }));
            root.insert(QStringLiteral("selectionMask"),
                        QString::fromLatin1(imageToBase64(bitmap.toImage())));
        }
    }
    return root;
}

/// Escribe el ZIP en `tmp` con `project.json` y un PNG por capa. Un proyecto de
/// un solo fotograma sale exactamente igual que en la v2; a partir del segundo,
/// los mazos se van dentro de un array "frames" y la numeración de las imágenes
/// sigue corriendo de un fotograma al siguiente para que no haya dos capas de
/// momentos distintos escribiendo en el mismo PNG.
bool saveZip(const Document &document, const QString &tmp, QString *error)
{
    const bool animado = document.frameCount() > 1;
    const int version = animado ? kAnimatedVersion : kVersion;
    QJsonObject root = jsonHead(document, version);

    int entrada = 0;
    QJsonArray frames;
    for (int f = 0; f < document.frameCount(); ++f) {
        const Document::Frame &frame = document.frame(f);
        QJsonArray layers;
        for (int i = 0; i < frame.layers.size(); ++i)
            layers.append(layerToJson(frame.layers[i], entrada + i, version));

        if (animado) {
            QJsonObject frameObj;
            frameObj.insert(QStringLiteral("duration"), frame.duration);
            frameObj.insert(QStringLiteral("activeLayer"), frame.activeLayer);
            frameObj.insert(QStringLiteral("layers"), layers);
            frames.append(frameObj);
        } else {
            root.insert(QStringLiteral("layers"), layers);
        }
        entrada += frame.layers.size();
    }
    if (animado)
        root.insert(QStringLiteral("frames"), frames);

    ZipArchive zip;
    if (!zip.openForWrite(tmp)) {
        if (error)
            *error = QStringLiteral("No se pudo crear %1: %2").arg(tmp, zip.lastError());
        return false;
    }
    if (!zip.add(projectEntry(),
                 QJsonDocument(root).toJson(QJsonDocument::Indented))) {
        if (error)
            *error = QStringLiteral("No se pudo escribir %1: %2")
                         .arg(projectEntry(), zip.lastError());
        return false;
    }
    int escritura = 0;
    for (int f = 0; f < document.frameCount(); ++f) {
        const Document::Frame &frame = document.frame(f);
        for (int i = 0; i < frame.layers.size(); ++i) {
            const Layer &layer = frame.layers[i];
            if (layer.isFolder())
                continue;           // la carpeta solo aparece en project.json
            // PNG: ya viene comprimido por dentro, se guarda sin pasar por deflate.
            if (!zip.add(imageEntry(escritura + i), imageToPng(layer.image()), true)) {
                if (error)
                    *error = QStringLiteral("No se pudo escribir la capa \"%1\": %2")
                                 .arg(layer.name(), zip.lastError());
                return false;
            }
        }
        escritura += frame.layers.size();
    }
    if (!zip.finish()) {
        if (error)
            *error = QStringLiteral("El proyecto quedó incompleto: %1").arg(zip.lastError());
        return false;
    }
    return true;
}

bool loadZip(Document &document, const QString &path, QString *error)
{
    ZipArchive zip;
    if (!zip.openForRead(path)) {
        if (error)
            *error = QStringLiteral("No se pudo abrir el ZIP de %1: %2")
                         .arg(path, zip.lastError());
        return false;
    }

    const QByteArray json = zip.read(projectEntry());
    if (json.isEmpty()) {
        if (error)
            *error = QStringLiteral("%1 no tiene %2: no es un proyecto guardado "
                                    "por NaixStudioPaint.")
                         .arg(path, projectEntry());
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        if (error)
            *error = QStringLiteral("JSON inválido: %1").arg(parseError.errorString());
        return false;
    }

    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("magic")).toString() != Magic) {
        if (error)
            *error = QStringLiteral("El archivo no es un proyecto NaixStudioPaint válido.");
        return false;
    }
    const int version = root.value(QStringLiteral("version")).toInt(1);
    if (version > kVersionLegible) {
        if (error)
            *error = QStringLiteral("El archivo es de una versión más nueva (%1). "
                                    "Actualiza NaixStudioPaint.").arg(version);
        return false;
    }

    return documentFromJson(document, root,
                            [&zip](const QJsonObject &layerObj, int index) {
                                const QString entry = layerObj.value(QStringLiteral("image"))
                                                          .toString(imageEntry(index));
                                return zip.read(entry);
                            },
                            error);
}

bool loadJson(Document &document, const QString &path, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("No se pudo abrir %1: %2").arg(path, file.errorString());
        return false;
    }
    const QByteArray data = file.readAll();
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        if (error)
            *error = QStringLiteral("JSON inválido: %1").arg(parseError.errorString());
        return false;
    }

    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("magic")).toString() != Magic) {
        if (error)
            *error = QStringLiteral("El archivo no es un proyecto NaixStudioPaint válido.");
        return false;
    }
    const int version = root.value(QStringLiteral("version")).toInt(1);
    if (version > kVersionLegible) {
        if (error)
            *error = QStringLiteral("El archivo es de una versión más nueva (%1). "
                                    "Actualiza NaixStudioPaint.").arg(version);
        return false;
    }

    return documentFromJson(document, root,
                            [](const QJsonObject &layerObj, int) {
                                return QByteArray::fromBase64(
                                    layerObj.value(QStringLiteral("data")).toString().toLatin1());
                            },
                            error);
}

} // namespace

bool ProjectIO::save(const Document &document, const QString &path, QString *error)
{
    // Se escribe en un provisional y se cambia el nombre al final: si se va la
    // luz o se acaba el disco a mitad, el .nsp anterior sigue ahí en vez de
    // quedar un archivo a medias.
    const QString tmp = path + QStringLiteral(".tmp");
    QFile::remove(tmp);

    if (!saveZip(document, tmp, error)) {
        QFile::remove(tmp);
        return false;
    }

    // rename() no pisa un archivo existente en Windows, así que primero se quita
    // el destino; para aquí el ZIP nuevo ya está completo en el disco.
    QFile destino(path);
    if (destino.exists() && !destino.remove()) {
        if (error)
            *error = QStringLiteral("No se pudo reemplazar %1: %2")
                         .arg(path, destino.errorString());
        QFile::remove(tmp);
        return false;
    }
    QFile provisional(tmp);
    if (!provisional.rename(path)) {
        if (error)
            *error = QStringLiteral("No se pudo colocar %1 en su sitio (queda en %2): %3")
                         .arg(path, tmp, provisional.errorString());
        return false;
    }
    return true;
}

bool ProjectIO::load(Document &document, const QString &path, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("No se pudo abrir %1: %2").arg(path, file.errorString());
        return false;
    }
    const QByteArray head = file.read(2);
    file.close();

    // Un .nsp empieza por "PK" si es el ZIP nuevo y por "{" si es el JSON de
    // siempre; por ahí se deciden las dos rutas de lectura.
    if (ZipArchive::looksLikeZip(head))
        return loadZip(document, path, error);
    return loadJson(document, path, error);
}

} // namespace nsp
