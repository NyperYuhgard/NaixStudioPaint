#include "io/KraReader.h"

#include "core/Document.h"
#include "core/Layer.h"
#include "io/ZipArchive.h"

#include <QByteArray>
#include <QBuffer>
#include <QFileInfo>
#include <QImage>
#include <QXmlStreamReader>
#include <QDebug>

#include <cstring>

namespace nsp {
namespace {

// ---- LZF ---------------------------------------------------------------

/// Descompresión LZF de una tesela de Krita, con la semántica exacta del
/// descompresor de Krita 5.3 (verificada byte a byte contra su binario). El
/// primer byte del bloque es la marca del compressor: 1 = datos comprimidos,
/// cualquier otro valor = la tesela en crudo; aquí solo llegan comprimidos y
/// no hay historial entre teselas, cada una se decodifica sola. ctrl < 32 es
/// una corrida literal de ctrl+1 bytes; si no, backreference: la longitud son
/// los 3 bits altos —cuando valen 7 el siguiente byte se les suma como
/// extensión—, el offset son los 5 bajos desplazados 8 bits más el byte
/// siguiente (bajo del offset) + 1, y a la longitud se le suman 2; la
/// referencia apunta hasta 8192 bytes hacia atrás dentro de la propia salida.
bool lzfDecode(const QByteArray &raw, int expect, QByteArray *out)
{
    const uchar *in = reinterpret_cast<const uchar *>(raw.constData());
    const int size = raw.size();
    out->resize(expect);
    char *o = out->data();
    int i = 0;      // posición en la entrada
    int outl = 0;   // bytes escritos en la salida
    while (i < size) {
        const uchar ctrl = in[i++];
        if (ctrl < 32) {
            const int n = ctrl + 1;
            if (i + n > size || outl + n > expect)
                return false;
            memcpy(o + outl, in + i, n);
            i += n;
            outl += n;
        } else {
            int len = ctrl >> 5;
            int off = (ctrl & 0x1f) << 8;
            if (len == 7) {
                if (i >= size)
                    return false;
                len += in[i++]; // extensión de longitud
            }
            if (i >= size)
                return false;
            off += in[i++] + 1; // bajo del offset
            len += 2;
            if (outl < off || outl + len > expect)
                return false;
            const char *src = o + outl - off;
            for (int k = 0; k < len; ++k)
                o[outl + k] = src[k];
            outl += len;
        }
    }
    return outl == expect;
}

/// Inverso del «linearizeColors» de Krita: los píxeles comprimidos vienen con
/// los canales en planos separados (todos los A, luego todos los R, ...) y aquí
/// se intercalan de nuevo.
void delinearizeColors(const QByteArray &input, char *output,
                       int dataSize, int pixelSize)
{
    const int stride = dataSize / pixelSize;
    for (int p = 0; p < dataSize; ++p)
        output[p] = input[(p % pixelSize) * stride + p / pixelSize];
}

// ---- tiled store -------------------------------------------------------

// El store no anota en ningún sitio cómo guarda los canales, pero en todos los
// archivos que he podido comparar contra su propia `mergedimage.png` son
// `B,G,R,A` con el alfa SIN multiplicar: el ARGB32 de Qt, que es el formato con
// el que Krita maneja los píxeles sueltos. Las imágenes del documento van en
// ARGB32 premultiplicado, así que el multiplicado se hace al leer. Los píxeles
// vacíos conservan el color que tenían antes de vaciarse, porque Krita no lo
// borra al bajar el alfa a cero: con alfa cero se devuelven transparentes del
// tirón, para que no se cuele ningún resto.

/// Cuatro bytes del store convertidos al QRgb premultiplicado que esperan las
/// imágenes del documento.
inline QRgb storeToRgba32(const char *p)
{
    const uchar *b = reinterpret_cast<const uchar *>(p);
    const int a = b[3];
    if (a == 0)
        return 0;
    return qRgba(b[2] * a / 255, b[1] * a / 255, b[0] * a / 255, a);
}

/// El mismo píxel del store como color normal, para el relleno: QImage::fill
/// con un QColor premultiplica él solo, así que aquí los canales van sueltos.
inline QColor storeToColor(const char *p)
{
    const uchar *b = reinterpret_cast<const uchar *>(p);
    return QColor(b[2], b[1], b[0], b[3]);
}

/// Una tesela ya descomprimida, con su posición absoluta en el lienzo.
struct KraTile {
    int x0 = 0;
    int y0 = 0;
    QByteArray bytes;
};

/// Decodifica el payload de una capa (cabecera ASCII + teselas) en una imagen
/// del tamaño del canvas. Las coordenadas de las teselas son relativas a la
/// capa y vienen alineadas a la rejilla de 64, así que hay que sumarles el
/// desplazamiento que Krita anota en `x`/`y` del `<layer>`: sin eso, una capa
/// movida se pinta en su sitio viejo (en lipard.kra la `Lineart2` desplazada
/// 29 px en Y dejaba un 9,7 % de píxeles distintos; sumándolo baja al 3,1 %).
/// Las teselas pueden ser negativas o desbordar: se recortan. Lo que no cubre
/// ninguna tesela vale `defaultPixel`.
bool decodeTileStore(const QByteArray &payload, const QByteArray &defaultPixel,
                     int width, int height, int offsetX, int offsetY,
                     QImage *image, QString *why)
{
    // Cabecera: VERSION n\n TILEWIDTH n\n TILEHEIGHT n\n PIXELSIZE n\n DATA n\n
    int pos = 0;
    auto nextLine = [&](QByteArray *line) {
        const int nl = payload.indexOf('\n', pos);
        if (nl < 0)
            return false;
        *line = payload.mid(pos, nl - pos);
        pos = nl + 1;
        return true;
    };
    int version = 0;
    int tileWidth = 0;
    int tileHeight = 0;
    int pixelSize = 0;
    int tileCount = 0;
    QByteArray line;
    bool ok = nextLine(&line);
    const QList<QByteArray> versionParts = line.split(' ');
    if (ok && versionParts.size() == 2 && versionParts[0] == "VERSION")
        version = versionParts[1].toInt();
    else
        ok = false;
    // Las cuatro líneas siguientes son idénticas en forma; un bucle las resuelve.
    struct { const char *key; int *value; } fields[] = {
        { "TILEWIDTH", &tileWidth }, { "TILEHEIGHT", &tileHeight },
        { "PIXELSIZE", &pixelSize }, { "DATA", &tileCount },
    };
    for (auto &field : fields) {
        if (!ok || !nextLine(&line)) {
            ok = false;
            break;
        }
        const QList<QByteArray> parts = line.split(' ');
        if (parts.size() != 2 || parts[0] != field.key) {
            ok = false;
            break;
        }
        *field.value = parts[1].toInt();
    }
    if (!ok || version != 2 || pixelSize != 4 || tileWidth <= 0 || tileHeight <= 0
        || tileCount < 0 || tileCount > 4000000) {
        if (why)
            *why = QStringLiteral("cabecera de teselas no soportada (Krita muy nuevo o archivo dañado)");
        return false;
    }
    if (defaultPixel.size() != pixelSize) {
        if (why)
            *why = QStringLiteral("píxel por defecto de tamaño inesperado");
        return false;
    }

    const int tileSize = tileWidth * tileHeight * pixelSize;

    QImage canvas(width, height, QImage::Format_ARGB32_Premultiplied);
    // Lo que no cubre ninguna tesela vale el píxel por defecto de la capa.
    canvas.fill(storeToColor(defaultPixel.constData()));

    auto readTile = [&](KraTile *tile) -> bool {
        const int nl = payload.indexOf('\n', pos);
        if (nl < 0) {
            if (why)
                *why = QStringLiteral("lista de teselas truncada");
            return false;
        }
        const QList<QByteArray> parts = payload.mid(pos, nl - pos).split(',');
        pos = nl + 1;
        if (parts.size() != 4) {
            if (why)
                *why = QStringLiteral("línea de tesela malformada");
            return false;
        }
        bool numOk = false;
        tile->x0 = parts[0].toInt(&numOk);
        if (!numOk) {
            if (why)
                *why = QStringLiteral("coordenada de tesela no numérica");
            return false;
        }
        tile->y0 = parts[1].toInt();
        const QByteArray comp = parts[2];
        const int size = parts[3].toInt();
        if (size < 0 || pos + size > payload.size()) {
            if (why)
                *why = QStringLiteral("tesela fuera del rango del archivo");
            return false;
        }
        const QByteArray raw = payload.mid(pos, size);
        pos += size;
        if (raw.isEmpty()) {
            if (why)
                *why = QStringLiteral("tesela vacía (%1,%2)").arg(tile->x0).arg(tile->y0);
            return false;
        }
        // Byte de marca del compressor: 1 = LZF sobre canales en planos,
        // cualquier otro = la tesela en crudo, ya intercalada. Con «none» no
        // hay marca.
        if (comp == "LZF" && uchar(raw[0]) == 1) {
            const QByteArray body = raw.mid(1);
            if (!lzfDecode(body, tileSize, &tile->bytes)) {
                if (why)
                    *why = QStringLiteral("bloqueo LZF corrupto en la tesela (%1,%2)")
                               .arg(tile->x0)
                               .arg(tile->y0);
                return false;
            }
            QByteArray interleaved(tileSize, '\0');
            delinearizeColors(tile->bytes, interleaved.data(), tileSize, pixelSize);
            tile->bytes = interleaved;
        } else {
            const int skip = comp == "LZF" ? 1 : 0;
            if (raw.size() - skip < tileSize) {
                if (why)
                    *why = QStringLiteral("tesela sin comprimir incompleta");
                return false;
            }
            tile->bytes = raw.mid(skip, tileSize);
        }
        return true;
    };

    auto blit = [&](const KraTile &tile) {
        // Volcado con recorte al lienzo: las teselas que desbordan el canto
        // existen porque la capa se pintó o transformó más allá de lo visible.
        const int x0 = tile.x0 + offsetX;
        const int y0 = tile.y0 + offsetY;
        const int tx0 = qMax(0, x0);
        const int ty0 = qMax(0, y0);
        const int tx1 = qMin(width, x0 + tileWidth);
        const int ty1 = qMin(height, y0 + tileHeight);
        for (int gy = ty0; gy < ty1; ++gy) {
            QRgb *dst = reinterpret_cast<QRgb *>(canvas.scanLine(gy));
            const char *src =
                tile.bytes.constData() + ((gy - y0) * tileWidth + (tx0 - x0)) * pixelSize;
            for (int gx = tx0; gx < tx1; ++gx)
                dst[gx] = storeToRgba32(src + (gx - tx0) * pixelSize);
        }
    };

    for (int t = 0; t < tileCount; ++t) {
        KraTile tile;
        if (!readTile(&tile))
            return false;
        blit(tile);
    }
    *image = canvas;
    return true;
}

// ---- maindoc.xml -------------------------------------------------------

struct KraLayerSpec {
    QString name;
    QString filename;
    QString nodeType;
    QString compositeOp;
    QString channelFlags;
    int opacity = 255;
    int x = 0;
    int y = 0;
    bool visible = true;
    bool locked = false;
    bool selected = false;
    /// 0 para las de arriba del todo; las de un grupo valen uno más que él. Lo
    /// apunta el parser porque es lo único que hace falta para reconstruir el
    /// árbol sobre el mazo plano del documento.
    int depth = 0;
};

bool esGrupo(const KraLayerSpec &spec)
{
    return spec.nodeType == QLatin1String("grouplayer");
}

/// Pasa la lista del XML —pre-orden, de arriba a abajo, con la profundidad de
/// cada entrada— al orden del mazo: de abajo a arriba, y con cada grupo delante
/// de lo suyo, que es como el documento guarda el árbol aplanado. `padres` sale
/// con el índice XML del grupo de cada entrada, o -1 si va suelta.
void ordenDelMazo(const QVector<KraLayerSpec> &specs, int desde, int fin, int padre,
                  QVector<int> &orden, QVector<int> &padres)
{
    if (desde >= fin)
        return;
    const int profundidad = specs[desde].depth;
    QVector<int> hermanos;
    QVector<int> fines;
    for (int i = desde; i < fin; ) {
        hermanos.append(i);
        int j = i + 1;
        while (j < fin && specs[j].depth > profundidad)
            ++j;
        fines.append(j);
        i = j;
    }
    // El último hermano del XML es el primero del mazo, y un grupo va antes que
    // lo suyo, que a su vez se recorre de abajo hacia arriba.
    for (int k = hermanos.size() - 1; k >= 0; --k) {
        const int i = hermanos[k];
        orden.append(i);
        padres[i] = padre;
        if (esGrupo(specs[i]))
            ordenDelMazo(specs, i + 1, fines[k], i, orden, padres);
    }
}

/// Krita guarda en `channelflags` un 1 por cada canal activo de la capa, en el
/// mismo orden que los canales del colorspace. Con RGBA el último carácter es
/// el alfa, y cuando está a 0 el usuario le ha bloqueado el alfa a la capa:
/// Krita la deja fuera de su propio aplanado. Probado contra mergedimage.png
/// en los veinte proyectos de prueba: importar esas capas tal cual sube el
/// desacuerdo del 2 % al 98 %, así que se omiten y se avisa.
bool alphaBloqueadoEnKrita(const KraLayerSpec &spec)
{
    return spec.channelFlags.size() == 4
           && spec.channelFlags.at(3) == QLatin1Char('0');
}

KraLayerSpec readLayerAttrs(const QXmlStreamAttributes &a)
{
    // Ojo: QXmlStreamAttributes no tiene value(nombre, porDefecto) de dos
    // argumentos sin namespace; value(a, b) se resuelve como
    // value(namespaceUri, nombre) y devuelve vacío. Se aplica el defecto aquí.
    auto attr = [&a](const char *name, const QString &def) {
        const QStringView v = a.value(QLatin1String(name));
        return v.isEmpty() ? def : v.toString();
    };
    KraLayerSpec spec;
    spec.name = attr("name", QString());
    spec.filename = attr("filename", QString());
    spec.nodeType = attr("nodetype", QStringLiteral("paintlayer"));
    spec.compositeOp = attr("compositeop", QStringLiteral("normal"));
    spec.channelFlags = attr("channelflags", QString());
    spec.opacity = qBound(0, attr("opacity", QStringLiteral("255")).toInt(), 255);
    // Esquina del recuadro de la capa dentro del lienzo; las teselas vienen
    // relativas a ella.
    spec.x = attr("x", QStringLiteral("0")).toInt();
    spec.y = attr("y", QStringLiteral("0")).toInt();
    spec.visible = attr("visible", QStringLiteral("1")) == QLatin1String("1");
    spec.locked = attr("locked", QStringLiteral("0")) == QLatin1String("1");
    spec.selected = attr("selected", QStringLiteral("0")) == QLatin1String("1");
    return spec;
}

/// Lee una lista `<layers>` dejando al lector en su EndElement. Krita anida
/// las capas de un grupo dentro del `<layer>` del grupo, y lista todo de
/// arriba hacia abajo.
void readLayersList(QXmlStreamReader &xr, QVector<KraLayerSpec> &out, int depth)
{
    while (xr.readNextStartElement()) {
        if (xr.name() != QLatin1String("layer")) {
            xr.skipCurrentElement();
            continue;
        }
        KraLayerSpec spec = readLayerAttrs(xr.attributes());
        spec.depth = depth;
        if (esGrupo(spec) && depth < 32) {
            out.append(spec);
            // Consumir los hijos del grupo hasta su </layer>.
            while (xr.readNextStartElement()) {
                if (xr.name() == QLatin1String("layers"))
                    readLayersList(xr, out, depth + 1);
                else
                    xr.skipCurrentElement();
            }
        } else {
            out.append(spec);
            // Hay que consumir el elemento entero: con `<layer/>` autocerrado,
            // QXmlStreamReader emite además su EndElement implícito, y si no se
            // salta, el readNextStartElement de arriba lo ve y corta el bucle
            // antes de la siguiente capa (así se perdía la última).
            xr.skipCurrentElement();
        }
    }
}

BlendMode blendFromKrita(const QString &op, bool *conEquivalente = nullptr)
{
    auto resultado = [conEquivalente](BlendMode modo, bool equivalente) {
        if (conEquivalente)
            *conEquivalente = equivalente;
        return modo;
    };
    if (op == QLatin1String("normal"))
        return resultado(BlendMode::Normal, true);
    if (op == QLatin1String("multiply"))
        return resultado(BlendMode::Multiply, true);
    if (op == QLatin1String("screen"))
        return resultado(BlendMode::Screen, true);
    if (op == QLatin1String("overlay"))
        return resultado(BlendMode::Overlay, true);
    if (op == QLatin1String("svg-add") || op == QLatin1String("add")
        || op == QLatin1String("dodge"))
        return resultado(BlendMode::Add, true);
    if (op == QLatin1String("subtract"))
        return resultado(BlendMode::Subtract, true);
    // darken, lighten, pin_light, heat_glow_freeze_reflect_hybrid y compañía no
    // tienen equivalente en nsp: se pintan como Normal y se avisa al abrir.
    return resultado(BlendMode::Normal, false);
}

/// El aplanado que Krita deja en mergedimage.png, siempre fiable.
QImage loadMergedImage(ZipArchive &zip)
{
    const QByteArray png = zip.read(QStringLiteral("mergedimage.png"));
    if (png.isEmpty())
        return QImage();
    QImage image;
    image.loadFromData(png, "PNG");
    return image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

bool loadFlatFallback(Document &document, ZipArchive &zip, const QString &docName,
                      int width, int height, QString *error)
{
    const QImage merged = loadMergedImage(zip);
    if (merged.isNull()) {
        if (error)
            *error = QStringLiteral("El archivo de Krita no se pudo decodificar y "
                                    "tampoco trae imagen aplanada de respaldo.");
        return false;
    }
    document = Document(width > 0 ? width : merged.width(),
                        height > 0 ? height : merged.height(), docName);
    document.layers().clear();
    document.addLayerWithImage(QStringLiteral("Krita"), merged);
    if (error)
        *error = QStringLiteral("Aviso: el .kra no se pudo separar en capas; "
                                "se cargó la imagen aplanada de Krita.");
    return true;
}

} // namespace

namespace KraReader {

bool isKraPath(const QString &path)
{
    return path.endsWith(QStringLiteral(".kra"), Qt::CaseInsensitive);
}

bool load(Document &document, const QString &path, QString *error)
{
    ZipArchive zip;
    if (!zip.openForRead(path)) {
        if (error)
            *error = QStringLiteral("No se pudo abrir el ZIP del .kra (%1): %2")
                         .arg(path, zip.lastError());
        return false;
    }

    const QByteArray xml = zip.read(QStringLiteral("maindoc.xml"));
    if (xml.isEmpty()) {
        // Sin maindoc no hay capas que separar, pero si Krita dejó su aplanado
        // dentro del ZIP todavía se puede importar el dibujo entero.
        QString aviso;
        if (!loadFlatFallback(document, zip, QFileInfo(path).completeBaseName(), 0, 0, &aviso)) {
            if (error)
                *error = QStringLiteral("El .kra no trae maindoc.xml, ni imagen "
                                        "aplanada de respaldo.");
            return false;
        }
        if (error)
            *error = QStringLiteral("El .kra no trae maindoc.xml.\n%1").arg(aviso);
        return true;
    }

    QString docName;
    QString colorSpace;
    int width = 0;
    int height = 0;
    QVector<KraLayerSpec> specs;

    QXmlStreamReader xr(xml);
    xr.setNamespaceProcessing(false); // el DOCTYPE apunta a una DTD externa
    while (!xr.atEnd()) {
        xr.readNextStartElement();
        if (xr.name() == QLatin1String("IMAGE")) {
            const QXmlStreamAttributes a = xr.attributes();
            width = a.value(QStringLiteral("width")).toInt();
            height = a.value(QStringLiteral("height")).toInt();
            docName = a.value(QStringLiteral("name")).toString();
            colorSpace = a.value(QStringLiteral("colorspacename")).toString();
            while (xr.readNextStartElement()) {
                if (xr.name() == QLatin1String("layers"))
                    readLayersList(xr, specs, 0);
                else
                    xr.skipCurrentElement();
            }
            break;
        }
    }
    if (docName.isEmpty() || width <= 0 || height <= 0) {
        if (error)
            *error = QStringLiteral("maindoc.xml sin imagen o con tamaño inválido.");
        return false;
    }

    if (qEnvironmentVariableIsSet("NSP_KRA_DEBUG"))
        qWarning("kra-debug %s: %d capas en el XML, colorspace '%s'",
                 path.toUtf8().constData(), static_cast<int>(specs.size()),
                 colorSpace.toUtf8().constData());

    if (colorSpace != QLatin1String("RGBA")) {
        // CMYK, 16 bits, floating point... fuera del alcance experimental.
        if (qEnvironmentVariableIsSet("NSP_KRA_DEBUG"))
            qWarning("kra-debug %s: colorspace '%s' no RGBA -> aplanado",
                     path.toUtf8().constData(), colorSpace.toUtf8().constData());
        return loadFlatFallback(document, zip, docName, width, height, error);
    }

    document = Document(width, height, docName);
    document.layers().clear();
    // El XML lista de arriba a abajo; el vector del documento va de abajo
    // hacia arriba. Antes de tocar nada se traduce el orden y se apunta de qué
    // grupo cuelga cada entrada.
    const int total = static_cast<int>(specs.size());
    QVector<int> orden;
    QVector<int> padres(total, -1);
    ordenDelMazo(specs, 0, total, -1, orden, padres);
    QVector<qint64> idDelSpec(total, 0);
    int decoded = 0;
    qint64 activoId = 0;
    QStringList omitidas;
    QStringList aproximadas;
    for (int i : orden) {
        const KraLayerSpec &spec = specs[i];
        const qint64 padre = padres[i] >= 0 ? idDelSpec[padres[i]] : 0;
        if (qEnvironmentVariableIsSet("NSP_KRA_DEBUG"))
            qWarning("kra-debug   spec '%s' type=%s file=%s depth=%d",
                     spec.name.toUtf8().constData(), spec.nodeType.toUtf8().constData(),
                     spec.filename.toUtf8().constData(), spec.depth);
        if (esGrupo(spec)) {
            // El grupo de Krita trae sus propias opacidad y mezcla. Con las de
            // fábrica sale pass-through y el aplanado es idéntico bit a bit al
            // de cuando los grupos se ignoraban.
            Layer carpeta = Layer::folder(spec.name.isEmpty() ? QStringLiteral("Grupo")
                                                              : spec.name);
            carpeta.setId(document.nextLayerId());
            carpeta.setParentId(padre);
            carpeta.setVisible(spec.visible);
            carpeta.setOpacity(spec.opacity / 255.0);
            bool grupoConModo = true;
            carpeta.setBlendMode(blendFromKrita(spec.compositeOp, &grupoConModo));
            if (!grupoConModo && spec.visible)
                aproximadas.append(QStringLiteral("%1 (%2)").arg(spec.name, spec.compositeOp));
            document.layers().push_back(carpeta);
            idDelSpec[i] = carpeta.id();
            continue;
        }
        if (spec.nodeType != QLatin1String("paintlayer") || spec.filename.isEmpty())
            continue; // vectoriales, máscaras y texto: por ahora se ignoran.
        if (alphaBloqueadoEnKrita(spec)) {
            omitidas.append(spec.name);
            if (qEnvironmentVariableIsSet("NSP_KRA_DEBUG"))
                qWarning("kra-debug   capa '%s' (%s) omitida: canales restringidos %s",
                         spec.name.toUtf8().constData(), spec.filename.toUtf8().constData(),
                         spec.channelFlags.toUtf8().constData());
            continue;
        }
        QImage layerImage;
        QString why;
        const QByteArray payload =
            zip.read(docName + QStringLiteral("/layers/") + spec.filename);
        const QByteArray defaultPixel =
            zip.read(docName + QStringLiteral("/layers/") + spec.filename
                     + QStringLiteral(".defaultpixel"));
        if (payload.isEmpty()
            || !decodeTileStore(payload, defaultPixel, width, height, spec.x, spec.y,
                                &layerImage, &why)) {
            if (qEnvironmentVariableIsSet("NSP_KRA_DEBUG"))
                qWarning("kra-debug   capa '%s' (%s): payload=%lld dp=%lld %s",
                         spec.name.toUtf8().constData(), spec.filename.toUtf8().constData(),
                         static_cast<long long>(payload.size()),
                         static_cast<long long>(defaultPixel.size()),
                         why.toUtf8().constData());
            if (error)
                *error = QStringLiteral("Aviso: la capa \"%1\" no se pudo decodificar (%2).\n%3")
                             .arg(spec.name, why, *error);
            continue;
        }
        Layer layer(width, height, spec.name.isEmpty() ? QStringLiteral("Capa") : spec.name);
        layer.setOpacity(spec.opacity / 255.0);
        layer.setVisible(spec.visible);
        layer.setLocked(spec.locked);
        bool conEquivalente = true;
        const BlendMode modo = blendFromKrita(spec.compositeOp, &conEquivalente);
        if (!conEquivalente && spec.visible)
            aproximadas.append(QStringLiteral("%1 (%2)").arg(spec.name, spec.compositeOp));
        layer.setBlendMode(modo);
        layer.setId(document.nextLayerId());
        layer.setParentId(padre);
        layer.image() = layerImage;
        document.layers().push_back(layer);
        if (spec.selected)
            activoId = layer.id();
        ++decoded;
    }

    if (decoded == 0)
        return loadFlatFallback(document, zip, docName, width, height, error);

    if (!omitidas.isEmpty() && error)
        *error = QStringLiteral("Aviso: Krita tenía %1 capa(s) con el canal alfa "
                                "bloqueado (%2), que no pinta en su propio "
                                "aplanado, así que tampoco se importaron.\n%3")
                     .arg(omitidas.size())
                     .arg(omitidas.join(QStringLiteral(", ")), *error);

    if (!aproximadas.isEmpty() && error)
        *error = QStringLiteral("Aviso: %1 capa(s) usan un modo de mezcla que "
                                "NaixStudioPaint no tiene todavía y se han "
                                "pintado como Normal: %2.\n%3")
                     .arg(aproximadas.size())
                     .arg(aproximadas.join(QStringLiteral(", ")), *error);

    // Un grupo cuyas capas no se pudieron traer, o que en Krita ya estaba vacío,
    // en la lista de capas sería una fila que no enseña nada. Se quita, de
    // arriba hacia abajo para no mover los índices que faltan por mirar.
    for (int i = document.layers().size() - 1; i >= 0; --i) {
        if (document.layers()[i].isFolder() && document.blockEnd(i) == i + 1)
            document.layers().remove(i);
    }

    int activo = document.layerIndexById(activoId);
    if (activo < 0)
        activo = document.layers().size() - 1;
    // Los ids se reparten sobre la marcha, con la reserva por si hace falta
    // saltarse los del aplanado. Si algún día se cruzan con un parent ya usado,
    // la capa se quedaría sin fila en la lista de capas: aquí se corta.
    document.reparentOrphans();
    document.setActiveLayer(activo);
    // Como al abrir un .nsp: la foto con la que nace todo documento no es un
    // paso de la animación, es el lienzo vacío de antes de importar.
    document.clearUndoHistory();

    // Compara la recomposición con el aplanado de Krita para poder medir qué
    // tan fiel sale cada archivo: NSP_KRA_DEBUG=1 ./NaixStudioPaint x.kra
    if (qEnvironmentVariableIsSet("NSP_KRA_DEBUG")) {
        const QImage mine = document.compositeImage();
        const QImage merged = loadMergedImage(zip);
        if (!mine.isNull() && !merged.isNull()) {
            mine.save(path + QStringLiteral(".mine.png"));
            merged.save(path + QStringLiteral(".merged.png"));
            int diff = 0;
            for (int y = 0; y < mine.height(); ++y) {
                const QRgb *a = reinterpret_cast<const QRgb *>(mine.constScanLine(y));
                const QRgb *b = reinterpret_cast<const QRgb *>(
                    y < merged.height() ? merged.constScanLine(y) : merged.constScanLine(0));
                for (int x = 0; x < mine.width(); ++x) {
                    const QRgb pa = a[x];
                    const QRgb pb = b[x];
                    if (qRed(pa) - qRed(pb) > 2 || qRed(pb) - qRed(pa) > 2
                        || qGreen(pa) - qGreen(pb) > 2 || qGreen(pb) - qGreen(pa) > 2
                        || qBlue(pa) - qBlue(pb) > 2 || qBlue(pb) - qBlue(pa) > 2
                        || qAlpha(pa) - qAlpha(pb) > 2 || qAlpha(pb) - qAlpha(pa) > 2)
                        ++diff;
                }
            }
            qWarning("kra-debug %s: %d/%d pixeles distintos (%.2f%%), %d/%d capas decodificadas",
                     path.toUtf8().constData(), diff, mine.width() * mine.height(),
                     100.0 * diff / (mine.width() * mine.height()), decoded, total);
        }
    }
    return true;
}

} // namespace KraReader

} // namespace nsp
