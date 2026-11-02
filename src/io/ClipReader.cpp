#include "io/ClipReader.h"

#include "core/Document.h"
#include "core/Layer.h"
#include "io/SqliteFile.h"

#include <miniz/miniz.h>

#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QSet>
#include <QVector2D>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>

namespace nsp {
namespace {

// ---- topes -----------------------------------------------------------------

/// Los topes del importador, todos por encima de lo que trae un .clip de verdad
/// (Prueba.clip: 2,4 MB, 12 chunks, 6 capas, 1,3 MB de SQLite y 9 externos). No
/// cortan trabajo limpio: solo evitan que un archivo mutilado se lleve la
/// memoria por delante.
constexpr qint64 kMaxArchivo = 512LL * 1024 * 1024;
constexpr int kMaxChunks = 200000;
constexpr qint64 kMaxBytesSqlite = 64LL * 1024 * 1024;
constexpr int kMaxCapas = 400;
constexpr int kMaxProfundidad = 64;
constexpr int kMaxFilas = 20000;
constexpr int kMaxTeselasPorCapa = 16384;
constexpr int kMaxLienzoLado = 32768;
constexpr int kMaxLadoTesela = 1024;
constexpr qint64 kMaxBytesDeck = 1LL * 1024 * 1024 * 1024;  // el mazo entero
constexpr int kMaxPixelesTesela = 4 * 1024 * 1024;
constexpr int kMaxCrudoTesela = 32 * 1024 * 1024;           // canales·w·h
constexpr int kMaxIdExterno = 4096;
constexpr int kMaxCadenaMipmap = 16;
constexpr qint64 kMaxBytesVector = 64LL * 1024 * 1024;   // el cuerpo de un externo
constexpr int kMaxTrazosVector = 40000;                  // trazos de una capa
constexpr int kMaxPuntosVector = 400000;                 // puntos de una capa
constexpr int kMaxCabeceraTrazo = 4096;
constexpr int kMaxRegistroPunto = 4096;
constexpr int kMaxObjetosVectorPorCapa = 4096;
constexpr double kMaxCoordenadaVector = 1000000.0;

// ---- el cursor -------------------------------------------------------------

/// Leer sobre el buffer mapeado sin salirse nunca de él. Todo lo que entra por
/// aquí viene del archivo, así que cada método comprueba antes de tocar memoria
/// y devuelve false si no cabe; ningún `memcpy` del importador es a ciegas.
class Lector
{
public:
    Lector(const uchar *base, qint64 bytes) : m_base(base), m_bytes(bytes) {}

    qint64 posicion() const { return m_pos; }
    bool disponible(qint64 n) const
    {
        return n >= 0 && m_pos <= m_bytes && n <= m_bytes - m_pos;
    }
    bool irA(qint64 p)
    {
        if (p < 0 || p > m_bytes)
            return false;
        m_pos = p;
        return true;
    }
    bool be16(quint32 *v)
    {
        if (!disponible(2))
            return false;
        *v = (quint32(m_base[m_pos]) << 8) | m_base[m_pos + 1];
        m_pos += 2;
        return true;
    }
    bool be32(quint32 *v)
    {
        if (!disponible(4))
            return false;
        *v = (quint32(m_base[m_pos]) << 24) | (quint32(m_base[m_pos + 1]) << 16)
             | (quint32(m_base[m_pos + 2]) << 8) | m_base[m_pos + 3];
        m_pos += 4;
        return true;
    }
    /// El único campo little endian del formato: el tamaño del bloque comprimido
    /// dentro de la cabecera de mosaico, que por lo demás es toda big endian.
    bool le32(quint32 *v)
    {
        if (!disponible(4))
            return false;
        *v = (quint32(m_base[m_pos + 3]) << 24) | (quint32(m_base[m_pos + 2]) << 16)
             | (quint32(m_base[m_pos + 1]) << 8) | m_base[m_pos];
        m_pos += 4;
        return true;
    }
    bool be64(quint64 *v)
    {
        quint32 alto = 0, bajo = 0;
        if (!be32(&alto) || !be32(&bajo))
            return false;
        *v = (quint64(alto) << 32) | bajo;
        return true;
    }
    /// Puntero a `n` bytes sin copiarlos; no avanza si no caben.
    bool bytes(qint64 n, const uchar **out)
    {
        if (!disponible(n))
            return false;
        *out = m_base + m_pos;
        m_pos += n;
        return true;
    }

private:
    const uchar *m_base = nullptr;
    qint64 m_bytes = 0;
    qint64 m_pos = 0;
};

/// `BlockDataBeginChunk` escrito en UTF-16BE, que es como viene en el archivo.
bool esEtiqueta(const uchar *d, const char *ascii, int caracteres)
{
    for (int i = 0; i < caracteres; ++i) {
        if (d[2 * i] != 0 || d[2 * i + 1] != uchar(ascii[i]))
            return false;
    }
    return true;
}

bool fallarEn(QString *error, const QString &motivo)
{
    if (error)
        *error = motivo;
    return false;
}

/// El archivo en memoria: mapeado si el sistema lo permite, leído si no. Un
/// .clip va de 2,3 a 351 MB en el corpus, así que el mapa merece la pena.
class Mapa
{
public:
    bool abrir(const QString &ruta, QString *error)
    {
        m_archivo.setFileName(ruta);
        if (!m_archivo.open(QIODevice::ReadOnly))
            return fallarEn(error, QStringLiteral("no se pudo abrir %1: %2")
                                      .arg(ruta, m_archivo.errorString()));
        const qint64 largo = m_archivo.size();
        if (largo <= 0)
            return fallarEn(error, QStringLiteral("el archivo está vacío"));
        if (largo > kMaxArchivo)
            return fallarEn(error, QStringLiteral("el .clip ocupa %1 MB, demasiado para "
                                                  "este lector").arg(largo / (1024 * 1024)));
        m_base = reinterpret_cast<const uchar *>(m_archivo.map(0, int(largo)));
        if (m_base) {
            m_bytes = largo;
            return true;
        }
        m_respaldo = m_archivo.readAll();
        if (m_respaldo.size() != largo)
            return fallarEn(error, QStringLiteral("se esperaban %1 bytes y se leyeron %2")
                                      .arg(largo).arg(m_respaldo.size()));
        m_base = reinterpret_cast<const uchar *>(m_respaldo.constData());
        m_bytes = largo;
        return true;
    }

    const uchar *base() const { return m_base; }
    qint64 bytes() const { return m_bytes; }

private:
    QFile m_archivo;
    QByteArray m_respaldo;
    const uchar *m_base = nullptr;
    qint64 m_bytes = 0;
};

} // namespace

namespace ClipReader {

bool isClipPath(const QString &path)
{
    return path.endsWith(QStringLiteral(".clip"), Qt::CaseInsensitive);
}

bool leerContenedor(const uchar *base, qint64 bytes, Contenedor *salida, QString *error)
{
    if (!base || bytes <= 0 || !salida)
        return fallarEn(error, QStringLiteral("no hay archivo que recorrer"));
    salida->chunks.clear();
    salida->externos.clear();
    salida->offsetSqlite = 0;
    salida->bytesSqlite = 0;
    salida->avisos.clear();

    Lector l(base, bytes);
    const uchar *magia = nullptr;
    if (!l.bytes(8, &magia) || std::memcmp(magia, "CSFCHUNK", 8) != 0)
        return fallarEn(error, QStringLiteral("no empieza con CSFCHUNK: no es un archivo "
                                              "de CLIP STUDIO PAINT"));
    quint64 declarado = 0;
    quint64 primerChunk = 0;
    if (!l.be64(&declarado) || !l.be64(&primerChunk))
        return fallarEn(error, QStringLiteral("la cabecera del contenedor se corta"));
    if (declarado > quint64(bytes))
        return fallarEn(error, QStringLiteral("el contenedor declara %1 bytes y el "
                                              "archivo corta en %2")
                                  .arg(declarado).arg(bytes));
    if (primerChunk < 24 || primerChunk > quint64(bytes))
        return fallarEn(error, QStringLiteral("el primer chunk se pone en el byte %1, "
                                              "donde no hay nada").arg(primerChunk));

    qint64 pos = qint64(primerChunk);
    qint64 offsetSegunCabecera = -1;
    int recorridos = 0;
    while (pos + 16 <= bytes) {
        if (++recorridos > kMaxChunks)
            return fallarEn(error, QStringLiteral("el contenedor encadena más de %1 "
                                                  "chunks").arg(kMaxChunks));
        Lector c(base, bytes);
        if (!c.irA(pos))
            break;
        const uchar *etiqueta = nullptr;
        quint64 largo = 0;
        if (!c.bytes(8, &etiqueta) || !c.be64(&largo))
            return fallarEn(error, QStringLiteral("el chunk del byte %1 no trae etiqueta "
                                                  "ni tamaño").arg(pos));
        const QString nombre = QString::fromLatin1(reinterpret_cast<const char *>(etiqueta), 8);
        salida->chunks.append(qMakePair(nombre, qint64(largo)));
        const qint64 payload = pos + 16;
        if (largo > quint64(bytes - payload))
            return fallarEn(error, QStringLiteral("el chunk %1 del byte %2 pide %3 bytes "
                                                  "y solo quedan %4")
                                      .arg(nombre).arg(pos).arg(largo).arg(bytes - payload));

        if (nombre == QLatin1String("CHNKHead")) {
            Lector h(base, bytes);
            if (!h.irA(payload))
                return fallarEn(error, QStringLiteral("la cabecera del dibujo no está en "
                                                      "el archivo"));
            quint64 version = 0, donde = 0, salto = 0;
            const uchar *identidad = nullptr;
            if (!h.be64(&version) || !h.be64(&donde) || !h.be64(&salto)
                || !h.bytes(qint64(salto), &identidad)) {
                return fallarEn(error, QStringLiteral("la cabecera del dibujo se corta a "
                                                      "mitad"));
            }
            offsetSegunCabecera = qint64(donde);
            if (version > 512)
                salida->avisos.append(QStringLiteral("Aviso: el archivo está escrito por "
                                                     "la versión %1 del formato.").arg(version));
        } else if (nombre == QLatin1String("CHNKExta")) {
            Lector e(base, bytes);
            if (!e.irA(payload))
                return fallarEn(error, QStringLiteral("un externo se sale del archivo"));
            quint64 largoId = 0;
            if (!e.be64(&largoId) || largoId == 0 || largoId > quint64(kMaxIdExterno))
                return fallarEn(error, QStringLiteral("un externo declara %1 bytes de "
                                                      "nombre").arg(largoId));
            const uchar *id = nullptr;
            quint64 cuerpo = 0;
            if (!e.bytes(qint64(largoId), &id) || !e.be64(&cuerpo))
                return fallarEn(error, QStringLiteral("el nombre de un externo se corta"));
            if (cuerpo > quint64(bytes - e.posicion()))
                return fallarEn(error, QStringLiteral("un externo pide %1 bytes de cuerpo")
                                    .arg(cuerpo));
            salida->externos.insert(
                QString::fromLatin1(reinterpret_cast<const char *>(id), int(largoId)),
                qMakePair(e.posicion(), qint64(cuerpo)));
        } else if (nombre == QLatin1String("CHNKSQLi")) {
            if (salida->bytesSqlite != 0)
                return fallarEn(error, QStringLiteral("el archivo trae más de una base"));
            if (largo > quint64(kMaxBytesSqlite))
                return fallarEn(error, QStringLiteral("la base empotrada pide %1 bytes")
                                    .arg(largo));
            salida->offsetSqlite = payload;
            salida->bytesSqlite = qint64(largo);
        } else if (nombre == QLatin1String("CHNKFoot")) {
            break;
        }

        const qint64 siguiente = payload + qint64(largo);
        if (siguiente <= pos)
            break;   // tamaño desbordado, o chunk de payload cero que no avanza
        pos = siguiente;
    }

    if (salida->bytesSqlite == 0)
        return fallarEn(error, QStringLiteral("el .clip no trae la base de datos del "
                                              "dibujo"));
    if (offsetSegunCabecera >= 0 && offsetSegunCabecera != salida->offsetSqlite - 16)
        salida->avisos.append(QStringLiteral("Aviso: la cabecera apunta a la base en otro "
                                             "byte; se hace caso del recorrido del "
                                             "contenedor."));
    return true;
}

} // namespace ClipReader

namespace {

// ---- las tablas ------------------------------------------------------------

/// Una tabla ya leída: sus nombres de columna, todas sus filas y un índice por
/// `MainId` para cruzar capas, mipmaps y externos.
struct Tabla
{
    QStringList nombres;
    QVector<QVector<SqlValue>> filas;
    QHash<qint64, int> porMainId;

    int ordinal(const QString &columna) const { return nombres.indexOf(columna); }

    /// El valor de una columna que puede no existir en otra versión de CLIP
    /// STUDIO: sin ordinal sale nulo y decide quien llama.
    const SqlValue &campo(const QVector<SqlValue> &fila, const QString &columna) const
    {
        static const SqlValue nulo;
        const int i = ordinal(columna);
        if (i < 0 || i >= fila.size())
            return nulo;
        return fila[i];
    }

    qint64 entero(const QVector<SqlValue> &fila, const QString &columna) const
    {
        return campo(fila, columna).comoEntero();
    }

    double real(const QVector<SqlValue> &fila, const QString &columna) const
    {
        return campo(fila, columna).comoReal();
    }

    QString texto(const QVector<SqlValue> &fila, const QString &columna) const
    {
        return campo(fila, columna).comoTexto();
    }
};

bool leerTabla(const SqliteFile &db, const QString &nombre, Tabla *tabla, QString *error)
{
    tabla->nombres.clear();
    tabla->filas.clear();
    tabla->porMainId.clear();
    qint64 raiz = 0;
    if (!db.columnas(nombre, &tabla->nombres, &raiz, error))
        return false;
    const int mainId = tabla->ordinal(QStringLiteral("MainId"));
    bool demasiadoGrande = false;
    QString problema;
    // Sin índices no hay más que recorrer el árbol entero, y es barato: las
    // tablas de un .clip se cuentan con decenas de filas.
    const bool ok = db.escanear(raiz, tabla->nombres.size(),
                                [&](const QVector<SqlValue> &fila) {
        if (tabla->filas.size() >= kMaxFilas) {
            demasiadoGrande = true;
            return false;
        }
        if (mainId >= 0 && mainId < fila.size())
            tabla->porMainId.insert(fila[mainId].comoEntero(), tabla->filas.size());
        tabla->filas.append(fila);
        return true;
    }, &problema);
    if (demasiadoGrande)
        return fallarEn(error, QStringLiteral("la tabla %1 tiene más de %2 filas")
                                  .arg(nombre).arg(kMaxFilas));
    if (!ok || !problema.isEmpty())
        return fallarEn(error, QStringLiteral("%1: %2").arg(nombre,
                            problema.isEmpty() ? QStringLiteral("el árbol no se recorrió")
                                               : problema));
    return true;
}

/// Por qué una capa que no es carpeta no trajo ningún ráster. Solo sirve para
/// redactar el aviso: lo que decide es la cadena de mipmaps, no `LayerType`, que
/// en Prueba.clip vale 1584 en «Papel» y 0 en «Poderoso lineart 1» teniendo las
/// dos dibujo.
QString motivoDeCapaSinRaster(const Tabla &capas, const QVector<SqlValue> &fila)
{
    if (capas.entero(fila, QStringLiteral("VectorNormalStrokeIndex")) != 0)
        return QStringLiteral("es un trazo vectorial");
    if (capas.entero(fila, QStringLiteral("FilterLayerV132")) != 0)
        return QStringLiteral("es una capa de filtro");
    if (capas.entero(fila, QStringLiteral("LayerType")) & 256)
        return QStringLiteral("es de texto, 3D o cámara");
    return QStringLiteral("no guarda ráster");
}

// ---- las capas vectoriales --------------------------------------------------

enum Curva { CurvaRecta, CurvaQuadratica, CurvaCubica, CurvaSinReconocer };
enum TipoTrazo { TrazoNormal, TrazoRegla, TrazoMarco, TrazoSinReconocer };

/// Un punto de un trazo: su posición en coordenadas de lienzo, los puntos de
/// control del segmento que SALE de él (el último punto cierra la curva cuando
/// el trazo es cerrado) y los factores con los que modula el grosor y la
/// opacidad nominales del trazo.
struct PuntoVector
{
    QPointF posicion;
    QPointF controles[2];
    int nControles = 0;
    double factorAncho = 1.0;
    double factorOpacidad = 1.0;
};

/// Un trazo ya reducido a lo que se puede pintar: el color principal, el grosor
/// y la opacidad con los factores de sus puntos ya promediados, la curva y si
/// se cierra.
struct TrazoVector
{
    QColor color;
    double grosor = 1.0;
    double opacidad = 1.0;
    bool cerrado = false;
    Curva curva = CurvaRecta;
    QVector<PuntoVector> puntos;
};

bool palabraBe(const uchar *d, qint64 largo, qint64 pos, quint32 *v)
{
    if (pos < 0 || pos + 4 > largo)
        return false;
    *v = (quint32(d[pos]) << 24) | (quint32(d[pos + 1]) << 16)
         | (quint32(d[pos + 2]) << 8) | d[pos + 3];
    return true;
}

/// Los números de un trazo son big endian como todo el archivo, y un NaN o un
/// infinito en una coordenada dejaría un QPainterPath basura: salen como fallo.
bool realBe(const uchar *d, qint64 largo, qint64 pos, double *v)
{
    if (pos < 0 || pos + 8 > largo)
        return false;
    quint64 crudo = 0;
    for (int i = 0; i < 8; ++i)
        crudo = (crudo << 8) | d[pos + i];
    double salida;
    std::memcpy(&salida, &crudo, sizeof(salida));
    if (!std::isfinite(salida))
        return false;
    *v = salida;
    return true;
}

bool realBe32(const uchar *d, qint64 largo, qint64 pos, double *v)
{
    quint32 crudo = 0;
    if (!palabraBe(d, largo, pos, &crudo))
        return false;
    const float salida = *reinterpret_cast<const float *>(&crudo);
    if (!std::isfinite(salida))
        return false;
    *v = double(salida);
    return true;
}

/// La categoría del trazo, por los tres bits que se conocen (0x1 normal, 0x4 de
/// regla, 0x8 de marco). Más de un bit a la vez es ambiguo y se queda sin usar.
TipoTrazo tipoDeTrazo(quint32 banderas)
{
    switch (banderas & 0x0Du) {
    case 0x01:
        return TrazoNormal;
    case 0x04:
        return TrazoRegla;
    case 0x08:
        return TrazoMarco;
    default:
        return TrazoSinReconocer;
    }
}

/// Qué geometría tienen los segmentos. La spline de CLIP STUDIO no tiene regla
/// de interpolación conocida, así que se toma por polilínea, igual que el
/// exportador de referencia.
Curva curvaDeTrazo(quint32 banderas)
{
    switch (banderas & 0xF0u) {
    case 0x10:
    case 0x80:
        return CurvaRecta;
    case 0x20:
        return CurvaQuadratica;
    case 0x40:
        return CurvaCubica;
    default:
        return CurvaSinReconocer;
    }
}

/// Si la combinación de tamaños y banderas del registro es una de las que se
/// entienden. El corpus de CLIP STUDIO da cuatro pares (cabecera, sección de
/// puntos): 76/72 de regla, 88/72 y 92/76 de trazo normal y 96/72 de marco, y el
/// tamaño del registro de punto dice la curva: 88 recta o spline, 104
/// cuadrática, 120 cúbica. Lo que no encaja no se adivina: se cuenta y se deja
/// de pintar.
bool layoutEntendible(quint32 cabecera, quint32 seccion, quint32 punto,
                      TipoTrazo tipo, Curva curva)
{
    const bool cabeceraBuena
        = (tipo == TrazoNormal && ((cabecera == 88 && seccion == 72)
                                   || (cabecera == 92 && seccion == 76)))
          || (tipo == TrazoRegla && cabecera == 76 && seccion == 72)
          || (tipo == TrazoMarco && cabecera == 96 && seccion == 72);
    const bool puntoBueno
        = ((curva == CurvaRecta && punto == 88) || (curva == CurvaQuadratica && punto == 104)
           || (curva == CurvaCubica && punto == 120));
    return tipo != TrazoSinReconocer && curva != CurvaSinReconocer && cabeceraBuena
           && puntoBueno;
}

/// Recorrer el cuerpo externo de un objeto vectorial: la sucesión de registros
/// de trazo, cada uno con su cabecera y `cuenta` registros de punto detrás. Los
/// trazos con una cabecera que no se entiende no son un error de archivo, son
/// otra versión de CLIP STUDIO: se cuentan en `sinEntender` y se pasan de largo,
/// así que el aviso dice cuántos se quedaron fuera.
bool leerTrazosVector(const uchar *cuerpo, qint64 largo, QVector<TrazoVector> *trazos,
                      int *sinEntender, QString *error)
{
    qint64 i = 0;
    qint64 puntosLeidos = 0;
    while (i + 20 <= largo) {
        quint32 cabecera = 0, seccion = 0, punto = 0, cuenta = 0;
        if (!palabraBe(cuerpo, largo, i, &cabecera)
            || !palabraBe(cuerpo, largo, i + 4, &seccion)
            || !palabraBe(cuerpo, largo, i + 8, &punto)
            || !palabraBe(cuerpo, largo, i + 16, &cuenta))
            return fallarEn(error, QStringLiteral("la cabecera de un trazo se corta"));
        if (cabecera < 20 || cabecera > quint32(kMaxCabeceraTrazo)
            || punto > quint32(kMaxRegistroPunto))
            return fallarEn(error, QStringLiteral("un trazo declara una cabecera de %1 y "
                                                  "puntos de %2 bytes")
                                      .arg(cabecera).arg(punto));
        if (cuenta != 0 && punto == 0)
            return fallarEn(error, QStringLiteral("un trazo declara %1 puntos de cero bytes")
                                .arg(cuenta));
        const qint64 fin = i + qint64(cabecera) + qint64(cuenta) * qint64(punto);
        if (cuenta > quint32(kMaxPuntosVector) || fin > largo || fin <= i)
            return fallarEn(error, QStringLiteral("un trazo del byte %1 se sale del cuerpo "
                                                  "de %2 bytes")
                                .arg(i).arg(largo));
        if (trazos->size() >= kMaxTrazosVector
            || puntosLeidos + qint64(cuenta) > qint64(kMaxPuntosVector))
            return fallarEn(error, QStringLiteral("la capa vectorial tiene más de %1 "
                                                  "puntos").arg(kMaxPuntosVector));
        puntosLeidos += qint64(cuenta);

        quint32 banderas = 0;
        if (!palabraBe(cuerpo, largo, i + 20, &banderas))
            return fallarEn(error, QStringLiteral("las banderas de un trazo se cortan"));
        const TipoTrazo tipo = tipoDeTrazo(banderas);
        const Curva curva = curvaDeTrazo(banderas);
        if (!layoutEntendible(cabecera, seccion, punto, tipo, curva)) {
            if (sinEntender)
                ++*sinEntender;
            i = fin;
            continue;
        }

        TrazoVector trazo;
        trazo.curva = curva;
        trazo.cerrado = (banderas & 0x100u) != 0;
        quint32 r = 0, g = 0, b = 0;
        if (!palabraBe(cuerpo, largo, i + 40, &r) || !palabraBe(cuerpo, largo, i + 44, &g)
            || !palabraBe(cuerpo, largo, i + 48, &b))
            return fallarEn(error, QStringLiteral("el color de un trazo se corta"));
        // Cada canal es una palabra de 32 bits y el byte de arriba es el valor de
        // 8 bits que se pintó; los de abajo guardan precisión que aquí no hay
        // dónde usar.
        trazo.color = QColor(int(r >> 24), int(g >> 24), int(b >> 24));
        double opacidad = 1.0;
        if (!realBe(cuerpo, largo, i + 64, &opacidad) || opacidad < 0.0 || opacidad > 1.0)
            return fallarEn(error, QStringLiteral("la opacidad de un trazo no vale nada"));
        trazo.opacidad = opacidad;
        // El radio del pincel se mueve de sitio según el layout, y la regla no
        // tiene: sin radio se dibuja de un píxel, como el exportador de SVG.
        if (tipo != TrazoRegla) {
            const qint64 donde = tipo == TrazoMarco ? i + 84 : (cabecera == 92 ? i + 80 : i + 76);
            double radio = -1.0;
            if (realBe(cuerpo, largo, donde, &radio) && radio >= 0.0 && radio * 2.0 > 0.0)
                trazo.grosor = radio * 2.0;
        }

        // Los factores de cada punto modulan el grosor y la opacidad nominales.
        // Darles a los dos un grosor distinto por punto necesitaría reconstruir el
        // contorno a mano, así que se promedian y el trazo sale con uno solo.
        double sumaAncho = 0.0, sumaOpacidad = 0.0;
        int conAncho = 0, conOpacidad = 0;
        const qint64 basePuntos = i + qint64(cabecera);
        trazo.puntos.reserve(int(cuenta));
        for (quint32 n = 0; n < cuenta; ++n) {
            const qint64 p = basePuntos + qint64(n) * qint64(punto);
            PuntoVector nuevo;
            if (!realBe(cuerpo, largo, p, &nuevo.posicion.rx())
                || !realBe(cuerpo, largo, p + 8, &nuevo.posicion.ry())
                || std::fabs(nuevo.posicion.x()) > kMaxCoordenadaVector
                || std::fabs(nuevo.posicion.y()) > kMaxCoordenadaVector)
                return fallarEn(error, QStringLiteral("la posición de un punto no es una "
                                                     "coordenada de lienzo"));
            double factor = 0.0;
            if (realBe32(cuerpo, largo, p + 56, &factor) && factor >= 0.0
                && factor < 1.0e6) {
                nuevo.factorAncho = factor;
                sumaAncho += factor;
                ++conAncho;
            }
            if (realBe32(cuerpo, largo, p + 60, &factor) && factor >= 0.0 && factor <= 1.0) {
                nuevo.factorOpacidad = factor;
                sumaOpacidad += factor;
                ++conOpacidad;
            }
            const int cuantos = curva == CurvaCubica ? 2 : (curva == CurvaQuadratica ? 1 : 0);
            for (int c = 0; c < cuantos; ++c) {
                double x = 0.0, y = 0.0;
                const qint64 donde = p + 88 + qint64(c) * 16;
                if (!realBe(cuerpo, largo, donde, &x) || !realBe(cuerpo, largo, donde + 8, &y)
                    || std::fabs(x) > kMaxCoordenadaVector || std::fabs(y) > kMaxCoordenadaVector)
                    break;   // sin control el segmento sale recto, como en el SVG
                nuevo.controles[nuevo.nControles++] = QPointF(x, y);
            }
            trazo.puntos.append(nuevo);
        }
        if (conAncho > 0)
            trazo.grosor *= sumaAncho / conAncho;
        if (conOpacidad > 0)
            trazo.opacidad *= sumaOpacidad / conOpacidad;
        if (trazo.grosor > 0.0 && !trazo.puntos.isEmpty())
            trazos->append(trazo);
        i = fin;
    }
    return true;
}

/// Añadir al camino el segmento que va del punto de origen al destino, con los
/// controles del origen. Si la curva prometía controles y no los hay, el
/// segmento sale recto y el trazo se dibuja igual.
void anadirSegmento(QPainterPath *camino, const PuntoVector &origen, const QPointF &destino,
                    Curva curva)
{
    if (curva == CurvaQuadratica && origen.nControles >= 1) {
        camino->quadTo(origen.controles[0].x(), origen.controles[0].y(),
                       destino.x(), destino.y());
    } else if (curva == CurvaCubica && origen.nControles >= 2) {
        camino->cubicTo(origen.controles[0].x(), origen.controles[0].y(),
                        origen.controles[1].x(), origen.controles[1].y(),
                        destino.x(), destino.y());
    } else {
        camino->lineTo(destino.x(), destino.y());
    }
}

/// Pintar los trazos sobre el lienzo de la capa. El pincel de CLIP STUDIO tiene
/// forma, textura y mezclados propios que aquí no se pueden reproducir: cada
/// trazo sale con punta y unión redondas, el grosor nominal del pincel y el
/// color principal. Devuelve cuántos trazos se pintaron.
int pintarTrazos(QPainter *pintor, const QVector<TrazoVector> &trazos)
{
    pintor->setRenderHint(QPainter::Antialiasing, true);
    int pintados = 0;
    for (const TrazoVector &trazo : trazos) {
        const int alfa = int(qBound(0.0, trazo.opacidad, 1.0) * 255.0 + 0.5);
        if (alfa <= 0)
            continue;
        QColor color = trazo.color;
        color.setAlpha(alfa);
        if (trazo.puntos.size() == 1) {
            // Un trazo de un punto no tiene ningún segmento: es una gota, y se
            // pinta como el círculo que reproduce su propio grosor.
            const double radio = qMax(0.5, trazo.grosor / 2.0);
            const QPointF c = trazo.puntos.first().posicion;
            pintor->setPen(Qt::NoPen);
            pintor->setBrush(color);
            pintor->drawEllipse(c, radio, radio);
            pintor->setBrush(Qt::NoBrush);
            ++pintados;
            continue;
        }
        QPainterPath camino;
        camino.moveTo(trazo.puntos.first().posicion);
        for (int k = 1; k < trazo.puntos.size(); ++k)
            anadirSegmento(&camino, trazo.puntos[k - 1], trazo.puntos[k].posicion, trazo.curva);
        if (trazo.cerrado) {
            if (trazo.curva != CurvaRecta) {
                anadirSegmento(&camino, trazo.puntos.last(),
                               trazo.puntos.first().posicion, trazo.curva);
            }
            camino.closeSubpath();
        }
        QPen pena(color);
        pena.setCapStyle(Qt::RoundCap);
        pena.setJoinStyle(Qt::RoundJoin);
        pena.setWidthF(trazo.grosor);
        pintor->setPen(pena);
        pintor->drawPath(camino);
        ++pintados;
    }
    return pintados;
}

/// Si el lienzo no pasó del relleno con el que se empezó. El mipmap de una capa
/// de trazos suele estar vacío —CLIP STUDIO lo rellena al rasterizar—, y
/// entonces lo que hay que pintar son sus trazos, no lo que guarda el ráster.
bool sinPintura(const QImage &pixels, QRgb relleno)
{
    for (int y = 0; y < pixels.height(); ++y) {
        const QRgb *fila = reinterpret_cast<const QRgb *>(pixels.constScanLine(y));
        for (int x = 0; x < pixels.width(); ++x) {
            if (fila[x] != relleno)
                return false;
        }
    }
    return true;
}

// ---- la mezcla -------------------------------------------------------------

/// Los 29 valores de `LayerComposite` reducidos a los seis modos que tenemos.
BlendMode mezclaFromClip(qint64 codigo, bool *conEquivalente)
{
    auto resultado = [conEquivalente](BlendMode modo, bool equivalente) {
        if (conEquivalente)
            *conEquivalente = equivalente;
        return modo;
    };
    switch (codigo) {
    case 0:
        return resultado(BlendMode::Normal, true);
    case 2:
        return resultado(BlendMode::Multiply, true);
    case 5:
        return resultado(BlendMode::Subtract, true);
    case 8:
        return resultado(BlendMode::Screen, true);
    case 11:
    case 12:
        return resultado(BlendMode::Add, true);
    case 14:
        return resultado(BlendMode::Overlay, true);
    default:
        // Tint, shade, add-glow, hard-light, color-burn… CLIP STUDIO los pinta
        // y aquí no existen: salen como Normal y la capa se nombra en el aviso.
        return resultado(BlendMode::Normal, false);
    }
}

// ---- el Attribute ----------------------------------------------------------

/// La cabecera de un `Offscreen.Attribute`: cómo están empaquetados los mosaicos
/// y de qué color se rellena lo que no llegó a guardarse.
struct Atributo
{
    qint64 ancho = 0;        // bytes del lienzo de la capa
    qint64 alto = 0;
    qint64 rejillaAncho = 0; // mosaicos por fila
    qint64 rejillaAlto = 0;
    int canales = 0;         // 5 = alfa + BGRX, 4 = BGRX, 1 = máscara
    int relleno = 0;         // 0 transparente, 255 blanco opaco
};

bool palabra(const QByteArray &b, int i, quint32 *v)
{
    if (i < 0 || b.size() < 4 * (i + 1))
        return false;
    const uchar *d = reinterpret_cast<const uchar *>(b.constData()) + 4 * i;
    *v = (quint32(d[0]) << 24) | (quint32(d[1]) << 16) | (quint32(d[2]) << 8) | d[3];
    return true;
}

bool palabraEn(const QByteArray &b, qint64 offset, quint32 *v)
{
    if (offset < 0 || b.size() < offset + 4)
        return false;
    const uchar *d = reinterpret_cast<const uchar *>(b.constData()) + offset;
    *v = (quint32(d[0]) << 24) | (quint32(d[1]) << 16) | (quint32(d[2]) << 8) | d[3];
    return true;
}

/// Qué sección del Attribute es la que empieza con esa etiqueta UTF-16BE, o -1
/// si no se reconoce. Se compara en crudo en vez de descodificar: son tres
/// nombres fijos y el archivo no dice nada nuevo con uno desconocido.
int queSeccionEs(const uchar *d, quint32 caracteres)
{
    static const char *nombres[3] = {"Parameter", "InitColor", "BlockSize"};
    for (int i = 0; i < 3; ++i) {
        if (caracteres == quint32(std::strlen(nombres[i]))
            && esEtiqueta(d, nombres[i], int(caracteres)))
            return i;
    }
    return -1;
}

bool leerAtributo(const QByteArray &blob, Atributo *attr, QString *error)
{
    quint32 cabecera[4] = {0, 0, 0, 0};
    for (int i = 0; i < 4; ++i) {
        if (!palabra(blob, i, &cabecera[i]))
            return fallarEn(error, QStringLiteral("la cabecera del Attribute se corta"));
    }
    if (cabecera[0] != 16)
        return fallarEn(error, QStringLiteral("el Attribute empieza con %1, no con 16")
                            .arg(cabecera[0]));
    // Cada sección son cuatro bytes con el número de caracteres de su etiqueta,
    // la etiqueta en UTF-16BE, y su cuerpo; el largo declarado lo cubre todo.
    const qint64 total = qint64(cabecera[0]) + cabecera[1] + cabecera[2] + cabecera[3];
    if (total > blob.size())
        return fallarEn(error, QStringLiteral("el Attribute declara %1 bytes en %2")
                            .arg(total).arg(blob.size()));

    QByteArray cuerpos[3];
    qint64 pos = 16;
    for (int i = 0; i < 3; ++i) {
        const qint64 largo = qint64(cabecera[i + 1]);
        quint32 caracteres = 0;
        if (largo < 4 || pos + largo > blob.size() || !palabraEn(blob, pos, &caracteres)
            || caracteres == 0 || qint64(caracteres) * 2 + 4 > largo)
            return fallarEn(error, QStringLiteral("la sección %1 del Attribute no cabe")
                                .arg(i + 1));
        const int cual = queSeccionEs(
            reinterpret_cast<const uchar *>(blob.constData()) + pos + 4, caracteres);
        if (cual < 0)
            return fallarEn(error, QStringLiteral("el Attribute trae una sección que no "
                                                  "se reconoce"));
        cuerpos[cual] = blob.mid(int(pos + 4 + qint64(caracteres) * 2),
                                 int(largo - 4 - qint64(caracteres) * 2));
        pos += largo;
    }

    if (cuerpos[0].size() < 80)
        return fallarEn(error, QStringLiteral("el Parameter trae %1 bytes")
                            .arg(cuerpos[0].size()));
    quint32 v = 0;
    palabra(cuerpos[0], 0, &v); attr->ancho = v;
    palabra(cuerpos[0], 1, &v); attr->alto = v;
    palabra(cuerpos[0], 2, &v); attr->rejillaAncho = v;
    palabra(cuerpos[0], 3, &v); attr->rejillaAlto = v;
    // Las dieciséis palabras de empaquetado van después de esas cuatro, y la del
    // número total de canales es la cuarta de ellas.
    quint32 empaquetado = 0;
    if (!palabra(cuerpos[0], 7, &empaquetado))
        return fallarEn(error, QStringLiteral("el Parameter no llega al empaquetado"));
    attr->canales = int(empaquetado);

    quint32 relleno = 0;
    if (cuerpos[1].size() < 8 || !palabra(cuerpos[1], 1, &relleno))
        return fallarEn(error, QStringLiteral("el InitColor trae %1 bytes")
                            .arg(cuerpos[1].size()));
    attr->relleno = relleno == 1 ? 255 : 0;

    quint32 cab = 0, cuenta = 0;
    if (cuerpos[2].size() < 12 || !palabra(cuerpos[2], 0, &cab)
        || !palabra(cuerpos[2], 1, &cuenta) || cab != 12)
        return fallarEn(error, QStringLiteral("el BlockSize no empieza como toca"));
    if (cuenta > quint32(kMaxTeselasPorCapa) || cuerpos[2].size() < 12 + 4 * int(cuenta))
        return fallarEn(error, QStringLiteral("la capa declara %1 mosaicos").arg(cuenta));

    if (attr->ancho <= 0 || attr->alto <= 0 || attr->ancho > kMaxLienzoLado
        || attr->alto > kMaxLienzoLado)
        return fallarEn(error, QStringLiteral("la capa mide %1x%2")
                            .arg(attr->ancho).arg(attr->alto));
    // Los lados se acotan antes de multiplicarlos: dos 0xFFFFFFFF darían un
    // producto negativo y la rejilla pasaría por buena.
    if (attr->rejillaAncho <= 0 || attr->rejillaAlto <= 0
        || attr->rejillaAncho > qint64(kMaxTeselasPorCapa)
        || attr->rejillaAlto > qint64(kMaxTeselasPorCapa)
        || attr->rejillaAncho * attr->rejillaAlto > qint64(kMaxTeselasPorCapa))
        return fallarEn(error, QStringLiteral("la rejilla es de %1x%2 mosaicos")
                            .arg(attr->rejillaAncho).arg(attr->rejillaAlto));
    if (attr->canales != 1 && attr->canales != 4 && attr->canales != 5)
        return fallarEn(error, QStringLiteral("el Attribute declara %1 canales")
                            .arg(attr->canales));
    return true;
}

// ---- los mosaicos ----------------------------------------------------------

/// Descomprime el zlib de un mosaico. `qUncompress` no vale: espera su propia
/// cabecera de cuatro bytes y CLIP STUDIO escribe el stream tal cual.
bool descomprimirMosaico(const uchar *d, qint64 n, QByteArray *crudo, QString *error)
{
    if (n <= 0 || n > qint64(kMaxCrudoTesela))
        return fallarEn(error, QStringLiteral("un mosaico declara %1 bytes comprimidos")
                            .arg(n));
    const size_t esperado = size_t(crudo->size());
    const size_t hecho = tinfl_decompress_mem_to_mem(
        crudo->data(), esperado, d, size_t(n),
        TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    if (hecho == TINFL_DECOMPRESS_MEM_TO_MEM_FAILED)
        return fallarEn(error, QStringLiteral("el zlib de un mosaico está roto"));
    if (hecho != esperado)
        return fallarEn(error, QStringLiteral("el zlib de un mosaico dio %1 bytes de %2")
                            .arg(hecho).arg(esperado));
    return true;
}

/// Volcar un mosaico ya descomprimido sobre el lienzo de la capa. El bloque va
/// primero con el plano de alfa entero y después B, G, R y X intercalados; el
/// QImage es premultiplicado, así que la multiplicación se hace aquí.
bool pintarMosaico(const QByteArray &crudo, int canales, int ancho, int alto,
                   int x, int y, QImage *lienzo)
{
    const int pixeles = ancho * alto;
    if (pixeles <= 0 || pixeles > kMaxPixelesTesela
        || crudo.size() < int(qint64(canales) * pixeles))
        return false;
    for (int fila = 0; fila < alto; ++fila) {
        const int destinoFila = y + fila;
        if (destinoFila < 0 || destinoFila >= lienzo->height())
            continue;
        QRgb *base = reinterpret_cast<QRgb *>(lienzo->scanLine(destinoFila));
        for (int columna = 0; columna < ancho; ++columna) {
            const int destino = x + columna;
            if (destino < 0 || destino >= lienzo->width())
                continue;
            const int k = fila * ancho + columna;
            if (canales == 1) {
                // Una máscara no pinta: baja la opacidad de lo de abajo. En
                // premultiplicado es escalar los cuatro canales por su valor.
                const QRgb previo = base[destino];
                const int m = uchar(crudo[k]);
                base[destino]
                    = qRgba(qRed(previo) * m / 255, qGreen(previo) * m / 255,
                            qBlue(previo) * m / 255, qAlpha(previo) * m / 255);
                continue;
            }
            const int color = canales == 5 ? pixeles + k * 4 : k * 4;
            if (color + 3 >= crudo.size())
                return false;
            const int b = uchar(crudo[color]);
            const int g = uchar(crudo[color + 1]);
            const int r = uchar(crudo[color + 2]);
            // Con cinco canales el cuarto byte del cuarteto es relleno y el alfa
            // viene aparte; con cuatro, ese cuarto byte sí es el alfa.
            const int a = canales == 5 ? uchar(crudo[k]) : uchar(crudo[color + 3]);
            base[destino] = qRgba(r * a / 255, g * a / 255, b * a / 255, a);
        }
    }
    return true;
}

/// Recorrer el cuerpo de un `CHNKExta` y pintar lo que haya. Devuelve false solo
/// si el bloque está tan mal que la capa no se puede dar por buena; los mosaicos
/// que CLIP STUDIO no guardó (`presente == 0`) dejan el relleno y no avisan.
bool pintarBloque(const uchar *cuerpo, qint64 largo, const Atributo &attr, QImage *lienzo,
                  QString *error)
{
    qint64 i = 0;
    while (i + 8 <= largo) {
        Lector r(cuerpo + i, largo - i);
        quint32 total = 0, caracteres = 0;
        if (!r.be32(&total) || !r.be32(&caracteres))
            break;
        // El contenedor de mosaicos TERMINA en BlockStatus y BlockCheckSum, que
        // empiezan por el número de caracteres de su etiqueta (11 y 13) justo
        // donde los bloques llevan su tamaño total: pararse ahí es obligatorio.
        if (total < 40 || qint64(total) > largo - i || caracteres != 19)
            break;
        const uchar *etiqueta = nullptr;
        if (!r.bytes(38, &etiqueta) || !esEtiqueta(etiqueta, "BlockDataBeginChunk", 19))
            break;
        quint32 indice = 0, canales = 0, reservado = 0, ancho = 0, alto = 0, presente = 0;
        if (!r.be32(&indice) || !r.be16(&canales) || !r.be16(&reservado) || !r.be32(&ancho)
            || !r.be32(&alto) || !r.be32(&presente))
            return fallarEn(error, QStringLiteral("la cabecera de un mosaico se corta"));
        if (ancho == 0 || ancho > quint32(kMaxLadoTesela) || alto == 0
            || alto > quint32(kMaxLadoTesela))
            return fallarEn(error, QStringLiteral("un mosaico mide %1x%2")
                                .arg(ancho).arg(alto));
        if (qint64(indice) >= attr.rejillaAncho * attr.rejillaAlto)
            return fallarEn(error, QStringLiteral("el mosaico %1 no cabe en una rejilla "
                                                  "de %2")
                                    .arg(indice).arg(attr.rejillaAncho * attr.rejillaAlto));
        if (presente) {
            quint32 exterior = 0, interior = 0;
            if (!r.be32(&exterior) || !r.le32(&interior))
                return fallarEn(error, QStringLiteral("un mosaico no declara su tamaño"));
            const qint64 restante = qint64(total) - r.posicion();
            if (interior > quint32(kMaxCrudoTesela) || qint64(interior) > restante)
                return fallarEn(error, QStringLiteral("el bloque comprimido pide %1 bytes "
                                                      "y quedan %2")
                                    .arg(interior).arg(restante));
            const uchar *comprimido = nullptr;
            if (!r.bytes(qint64(interior), &comprimido))
                return fallarEn(error, QStringLiteral("el bloque comprimido se sale del "
                                                      "archivo"));
            const qint64 canalesBloque = qint64(canales) * ancho * alto;
            if (canales != quint32(attr.canales) || canalesBloque > qint64(kMaxCrudoTesela))
                return fallarEn(error, QStringLiteral("un mosaico trae %1 canales de %2")
                                    .arg(canales).arg(attr.canales));
            QByteArray crudo(int(canalesBloque), Qt::Uninitialized);
            QString falla;
            if (!descomprimirMosaico(comprimido, qint64(interior), &crudo, &falla))
                return fallarEn(error, falla);
            const int x = int(qint64(indice % attr.rejillaAncho) * ancho);
            const int y = int(qint64(indice / attr.rejillaAncho) * alto);
            if (!pintarMosaico(crudo, int(canales), int(ancho), int(alto), x, y, lienzo))
                return fallarEn(error, QStringLiteral("el mosaico %1 se sale del lienzo")
                                    .arg(indice));
        }
        i += qint64(total);
    }
    return true;
}

// ---- el rescate ------------------------------------------------------------

/// Los avisos, juntados. MainWindow enseña el texto en un cuadro de aviso cuando
/// la carga salió bien, así que cada línea empieza por «Aviso: ».
QString unirAvisos(const QStringList &avisos)
{
    return avisos.join(QLatin1Char('\n'));
}

/// El PNG que CLIP STUDIO deja en CanvasPreview, el equivalente del
/// mergedimage.png de Krita: siempre es un aplanado correcto. El aviso de «no
/// hubo más remedio» se apunta en `avisos` y `*error` sale con todo lo acumulado,
/// que MainWindow enseña junto.
bool cargarPreview(const Tabla &previews, Document &document, const QString &nombre,
                   int ancho, int alto, QStringList *avisos, QString *error)
{
    for (const QVector<SqlValue> &fila : previews.filas) {
        const QByteArray png = previews.campo(fila, QStringLiteral("ImageData")).comoBytes();
        if (png.isEmpty())
            continue;
        QImage imagen;
        imagen.loadFromData(png, "PNG");
        if (imagen.isNull())
            continue;
        const QImage planaSrc = imagen.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        const int w = ancho > 0 ? ancho : planaSrc.width();
        const int h = alto > 0 ? alto : planaSrc.height();
        QImage plana(w, h, QImage::Format_ARGB32_Premultiplied);
        plana.fill(Qt::transparent);
        const int filas = qMin(h, planaSrc.height());
        const int cols = qMin(w, planaSrc.width());
        for (int y = 0; y < filas; ++y) {
            std::memcpy(plana.scanLine(y), planaSrc.constScanLine(y), size_t(cols) * 4);
        }
        document = Document(w, h, nombre);
        document.layers().clear();
        document.addLayerWithImage(QStringLiteral("CLIP STUDIO"), plana);
        document.clearUndoHistory();
        if (avisos)
            avisos->append(QStringLiteral("Aviso: el .clip no se pudo separar en capas; "
                                          "se cargó la imagen aplanada de CLIP STUDIO."));
        if (error)
            *error = unirAvisos(avisos ? *avisos : QStringList());
        return true;
    }
    return fallarEn(error, QStringLiteral("el .clip no se pudo decodificar y tampoco "
                                          "trae aplanado de respaldo."));
}

} // namespace

namespace ClipReader {

bool load(Document &document, const QString &path, QString *error)
{
    Mapa mapa;
    if (!mapa.abrir(path, error))
        return false;

    Contenedor contenedor;
    if (!leerContenedor(mapa.base(), mapa.bytes(), &contenedor, error))
        return false;

    SqliteFile db;
    if (!db.open(mapa.base(), mapa.bytes(), contenedor.offsetSqlite, error))
        return false;

    const QString nombreArchivo = QFileInfo(path).completeBaseName();

    Tabla canvas, capas, mipmaps, infoMipmap, offs, previews, vectores;
    if (!leerTabla(db, QStringLiteral("Canvas"), &canvas, error))
        return false;
    if (!leerTabla(db, QStringLiteral("Layer"), &capas, error))
        return false;
    if (!leerTabla(db, QStringLiteral("Mipmap"), &mipmaps, error))
        return false;
    if (!leerTabla(db, QStringLiteral("MipmapInfo"), &infoMipmap, error))
        return false;
    if (!leerTabla(db, QStringLiteral("Offscreen"), &offs, error))
        return false;
    // CanvasPreview es opcional: sin ella no hay rescate, pero el archivo puede
    // abrirse igual de bien.
    leerTabla(db, QStringLiteral("CanvasPreview"), &previews, nullptr);
    // VectorObjectList tampoco es obligatoria: un dibujo todo de píxeles no la
    // trae. Cuando existe, sus filas son las capas vectoriales que hay que
    // pintar a mano.
    leerTabla(db, QStringLiteral("VectorObjectList"), &vectores, nullptr);

    QStringList avisos = contenedor.avisos;

    if (canvas.filas.isEmpty())
        return fallarEn(error, QStringLiteral("la tabla Canvas no trae ninguna fila"));
    const QVector<SqlValue> &filaLienzo = canvas.filas.first();
    const int ancho = int(qRound(canvas.real(filaLienzo, QStringLiteral("CanvasWidth"))));
    const int alto = int(qRound(canvas.real(filaLienzo, QStringLiteral("CanvasHeight"))));
    if (ancho <= 0 || alto <= 0 || ancho > kMaxLienzoLado || alto > kMaxLienzoLado)
        return fallarEn(error, QStringLiteral("el lienzo mide %1x%2").arg(ancho).arg(alto));
    if (canvas.filas.size() > 1)
        avisos.append(QStringLiteral("Aviso: el archivo trae %1 lienzos, los de un cómic "
                                     "de varias páginas, y solo se abre el primero.")
                          .arg(canvas.filas.size()));

    const qint64 raiz = canvas.entero(filaLienzo, QStringLiteral("CanvasRootFolder"));
    const qint64 activa = canvas.entero(filaLienzo, QStringLiteral("CanvasCurrentLayer"));
    const qint64 bytesCanal = canvas.entero(filaLienzo,
                                            QStringLiteral("CanvasChannelBytes"));

    // La cadena de ráster: Layer.LayerRenderMipmap -> Mipmap.BaseMipmapInfo -> la
    // fila de MipmapInfo con ThisScale al 100 -> Offscreen. Las otras escalas de
    // la cadena (50, 25, 12.5, 6.25) son mipmaps de zoom y se ignoran.
    auto offscreenDe = [&](qint64 idMipmap, qint64 *idOffscreen, double *escala) -> bool {
        *idOffscreen = 0;
        *escala = 100.0;
        if (idMipmap == 0)
            return false;
        const int f = mipmaps.porMainId.value(idMipmap, -1);
        if (f < 0)
            return false;
        qint64 info = mipmaps.entero(mipmaps.filas[f], QStringLiteral("BaseMipmapInfo"));
        double mejorEscala = -1.0;
        qint64 mejorOffscreen = 0;
        QSet<qint64> vistos;
        for (int dado = 0; dado < kMaxCadenaMipmap && info != 0 && !vistos.contains(info);
             ++dado) {
            vistos.insert(info);
            const int g = infoMipmap.porMainId.value(info, -1);
            if (g < 0)
                break;
            const QVector<SqlValue> &fila = infoMipmap.filas[g];
            const double e = infoMipmap.real(fila, QStringLiteral("ThisScale"));
            const qint64 off = infoMipmap.entero(fila, QStringLiteral("Offscreen"));
            if (off != 0) {
                if (e >= 99.5) {
                    *idOffscreen = off;
                    *escala = e;
                    return true;
                }
                if (e > mejorEscala) {
                    mejorEscala = e;
                    mejorOffscreen = off;
                }
            }
            info = infoMipmap.entero(fila, QStringLiteral("NextIndex"));
        }
        if (mejorOffscreen != 0) {
            *idOffscreen = mejorOffscreen;
            *escala = mejorEscala;
            return true;
        }
        return false;
    };

    // Offscreen.BlockData puede venir como TEXT o como BLOB en el mismo archivo,
    // y puede no venir: en los tres casos el id es la clave del mapa externo.
    auto idExterno = [&](const QVector<SqlValue> &fila) -> QString {
        const SqlValue &v = offs.campo(fila, QStringLiteral("BlockData"));
        if (v.tipo == SqlValue::Nulo)
            return QString();
        return QString::fromLatin1(v.datos);
    };

    /// El Attribute de un offscreen y su fila de tabla, para poder leer después
    /// el externo. Devuelve la fila o nullptr, con el motivo en `falla`.
    auto atributoDe = [&](qint64 idOffscreen, Atributo *attr,
                          const QVector<SqlValue> **filaOff, QString *falla) -> bool {
        const int f = offs.porMainId.value(idOffscreen, -1);
        if (f < 0) {
            *falla = QStringLiteral("la capa apunta a un offscreen que no está");
            return false;
        }
        *filaOff = &offs.filas[f];
        const QByteArray blob = offs.campo(offs.filas[f], QStringLiteral("Attribute"))
                                    .comoBytes();
        if (blob.isEmpty()) {
            *falla = QStringLiteral("el offscreen no trae Attribute");
            return false;
        }
        return leerAtributo(blob, attr, falla);
    };

    /// Pintar los mosaicos de un offscreen sobre `pixels`. Sin externo, o con un
    /// id que no está en el contenedor, se queda el relleno y no se avisa: son
    /// las escalas que CLIP STUDIO decidió no guardar.
    auto pintarOffscreen = [&](const QVector<SqlValue> &filaOff, const Atributo &attr,
                               QImage *pixels, QString *falla) -> bool {
        const QString id = idExterno(filaOff);
        if (id.isEmpty())
            return true;
        const auto externo = contenedor.externos.constFind(id);
        if (externo == contenedor.externos.constEnd())
            return true;
        return pintarBloque(mapa.base() + externo->first, externo->second, attr, pixels,
                            falla);
    };

    // Los objetos vectoriales de cada capa, ordenados por su MainId, que es el
    // orden en el que CLIP STUDIO los apila y el que hay que respetar al pintar.
    QHash<qint64, QVector<int>> objetosDeCapa;
    if (vectores.ordinal(QStringLiteral("LayerId")) >= 0
        && vectores.ordinal(QStringLiteral("MainId")) >= 0) {
        for (int f = 0; f < vectores.filas.size(); ++f) {
            const qint64 idCapa = vectores.entero(vectores.filas[f],
                                                  QStringLiteral("LayerId"));
            if (idCapa != 0)
                objetosDeCapa[idCapa].append(f);
        }
        for (auto it = objetosDeCapa.begin(); it != objetosDeCapa.end(); ++it) {
            std::sort(it->begin(), it->end(), [&](int a, int b) {
                return vectores.entero(vectores.filas[a], QStringLiteral("MainId"))
                       < vectores.entero(vectores.filas[b], QStringLiteral("MainId"));
            });
        }
    }

    /// Pintar la capa vectorial `mainId` sobre un lienzo nuevo del tamaño del
    /// dibujo. Sale false sin tocar `destino` si la capa no tiene objetos
    /// vectoriales o si sus trazos no se pueden leer, con el motivo en `falla`
    /// para el aviso; `nombre` solo se usa redactarlo.
    auto pintarVector = [&](qint64 mainId, const QString &nombre, QImage *destino,
                            QString *falla) -> bool {
        const QVector<int> indices = objetosDeCapa.value(mainId);
        if (indices.isEmpty())
            return false;
        if (indices.size() > kMaxObjetosVectorPorCapa) {
            *falla = QStringLiteral("trae más de %1 objetos vectoriales")
                         .arg(kMaxObjetosVectorPorCapa);
            return false;
        }
        QVector<TrazoVector> trazos;
        int sinEntender = 0;
        for (int f : indices) {
            const QString id = QString::fromLatin1(
                vectores.campo(vectores.filas[f], QStringLiteral("VectorData")).comoBytes());
            const auto externo = contenedor.externos.constFind(id);
            if (externo == contenedor.externos.constEnd()) {
                *falla = QStringLiteral("apunta a un externo que el contenedor no trae");
                return false;
            }
            if (externo->second > kMaxBytesVector) {
                *falla = QStringLiteral("sus trazos ocupan %1 bytes").arg(externo->second);
                return false;
            }
            QString fallaCuerpo;
            if (!leerTrazosVector(mapa.base() + externo->first, externo->second, &trazos,
                                  &sinEntender, &fallaCuerpo)) {
                *falla = fallaCuerpo;
                return false;
            }
        }
        QImage lienzo(ancho, alto, QImage::Format_ARGB32_Premultiplied);
        lienzo.fill(Qt::transparent);
        QPainter pintor(&lienzo);
        const int pintados = pintarTrazos(&pintor, trazos);
        pintor.end();
        if (pintados == 0) {
            *falla = sinEntender > 0
                         ? QStringLiteral("sus %1 trazos usan una cabecera que no se "
                                          "entiende").arg(sinEntender)
                         : QStringLiteral("no trae ningún trazo que pintar");
            return false;
        }
        if (sinEntender > 0)
            avisos.append(QStringLiteral("Aviso: %1 trazo(s) de «%2» usan una cabecera de "
                                         "otra versión de CLIP STUDIO y se pintan los "
                                         "demás.").arg(sinEntender).arg(nombre));
        *destino = lienzo;
        return true;
    };

    if (bytesCanal != 1) {
        avisos.append(QStringLiteral("Aviso: el dibujo guarda %1 bytes por canal (16 bits "
                                     "o CMYK), que este programa no pinta; se carga la "
                                     "imagen aplanada.").arg(bytesCanal));
        return cargarPreview(previews, document, nombreArchivo, ancho, alto, &avisos, error);
    }

    // El tope de memoria se comprueba con las cabeceras, antes de decodificar
    // nada: un lienzo grande con muchas capas no puede llegar a pedir teras.
    const int posibles = qMin(capas.filas.size(), kMaxCapas);
    if (qint64(ancho) * alto * 4 * posibles > kMaxBytesDeck)
        return fallarEn(error, QStringLiteral("el dibujo pide %1 capas de %2x%3, demasiado "
                                              "grande para este programa")
                              .arg(posibles).arg(ancho).arg(alto));

    document = Document(ancho, alto, nombreArchivo);
    document.layers().clear();

    QHash<qint64, qint64> idDeCapa;   // MainId de CLIP STUDIO -> id en el mazo
    bool algunaRecortada = false;
    QStringList sinRaster;
    QStringList recortadas;
    QStringList aproximadas;
    QStringList mascaras;
    int decodificadas = 0;
    int contadas = 0;

    // Decodificar una capa que no es carpeta y meterla en el mazo. Devuelve su id
    // del mazo si trajo dibujo —de mosaicos o de trazos—, y cero si no (filtro,
    // máscara, texto…).
    auto ponerCapa = [&](const QVector<SqlValue> &fila, qint64 padre) -> qint64 {
        const QString nombre = capas.texto(fila, QStringLiteral("LayerName"));
        const bool visible = (capas.entero(fila, QStringLiteral("LayerVisibility")) & 1) != 0;

        qint64 offscreen = 0;
        double escala = 100.0;
        QString falla;
        const QVector<SqlValue> *filaOff = nullptr;
        Atributo attr;
        QImage pixels;
        bool conRaster = false;
        if (offscreenDe(capas.entero(fila, QStringLiteral("LayerRenderMipmap")),
                        &offscreen, &escala)) {
            if (atributoDe(offscreen, &attr, &filaOff, &falla)) {
                if (attr.canales == 1) {
                    // Un ráster principal de un solo canal no es color: es una
                    // máscara, y esta capa no aporta dibujo propio.
                    falla = QStringLiteral("es una máscara de opacidad");
                } else {
                    // La rejilla de mosaicos siempre redondea a 256 por encima del
                    // lienzo declarado, así que lo que se pierde es solo lo que el
                    // Attribute dice que hay fuera del lienzo del dibujo.
                    if (attr.ancho > ancho || attr.alto > alto)
                        algunaRecortada = true;
                    pixels = QImage(ancho, alto, QImage::Format_ARGB32_Premultiplied);
                    pixels.fill(attr.relleno == 0 ? QRgb(0) : qRgba(255, 255, 255, 255));
                    if (escala < 99.5)
                        avisos.append(QStringLiteral("Aviso: «%1» solo guarda su dibujo "
                                                     "al %2%% de resolución.").arg(nombre)
                                          .arg(escala, 0, 'g', 4));
                    if (pintarOffscreen(*filaOff, attr, &pixels, &falla))
                        conRaster = true;
                    else
                        pixels = QImage();
                }
            }
        } else if (falla.isEmpty()) {
            falla = motivoDeCapaSinRaster(capas, fila);
        }

        // Una capa con objetos vectoriales se pinta de sus trazos cuando el ráster
        // no aporta nada: sin mipmap, o con el mipmap vacío que deja CLIP STUDIO
        // antes de rasterizarla. Si el ráster sí tiene píxeles, manda él.
        const qint64 idCapa = capas.entero(fila, QStringLiteral("MainId"));
        if (objetosDeCapa.contains(idCapa)
            && (!conRaster
                || sinPintura(pixels, attr.relleno == 0 ? QRgb(0)
                                                         : qRgba(255, 255, 255, 255)))) {
            QImage dibujo;
            QString fallaVector;
            if (pintarVector(idCapa, nombre, &dibujo, &fallaVector)) {
                pixels = dibujo;
                conRaster = true;
            } else if (!conRaster) {
                if (!fallaVector.isEmpty())
                    falla = fallaVector;
                else if (falla.isEmpty())
                    falla = motivoDeCapaSinRaster(capas, fila);
            } else if (!fallaVector.isEmpty()) {
                // El ráster se queda, pero está vacío y los trazos tampoco salieron:
                // la capa entra en el mazo sin enseñar nada, y eso se dice.
                avisos.append(QStringLiteral("Aviso: «%1» guarda trazos que no se pudieron "
                                             "pintar (%2) y sale vacía.")
                                  .arg(nombre, fallaVector));
            }
        }

        if (conRaster) {
            // La máscara de capa se multiplica sobre lo ya pintado. En el corpus
            // no hay ninguna, así que la ruta está sin verificar: si algo falla,
            // se avisa y la capa sale sin máscara en vez de romperse.
            const qint64 idMascara = capas.entero(fila, QStringLiteral("LayerLayerMaskMipmap"));
            if (idMascara != 0) {
                qint64 offMascara = 0;
                double sinUsar = 100.0;
                Atributo attrMascara;
                const QVector<SqlValue> *filaMascara = nullptr;
                QString fallaMascara;
                if (offscreenDe(idMascara, &offMascara, &sinUsar)
                    && atributoDe(offMascara, &attrMascara, &filaMascara, &fallaMascara)
                    && attrMascara.canales == 1
                    && pintarOffscreen(*filaMascara, attrMascara, &pixels, &fallaMascara)) {
                    // aplicada
                } else if (!nombre.isEmpty()) {
                    mascaras.append(nombre);
                }
            }
        } else {
            if (falla.isEmpty())
                falla = motivoDeCapaSinRaster(capas, fila);
            if (!nombre.isEmpty())
                sinRaster.append(QStringLiteral("%1 (%2)").arg(nombre, falla));
            return 0;
        }

        Layer capa(ancho, alto, nombre.isEmpty() ? QStringLiteral("Capa") : nombre);
        capa.setId(document.nextLayerId());
        capa.setParentId(padre);
        capa.setVisible(visible);
        capa.setLocked(capas.entero(fila, QStringLiteral("LayerLock")) != 0);
        const qint64 opacidad = capas.entero(fila, QStringLiteral("LayerOpacity"));
        capa.setOpacity(qBound<qint64>(qint64(0), opacidad, qint64(256)) / 256.0);
        bool conEquivalente = true;
        const qint64 codigo = capas.entero(fila, QStringLiteral("LayerComposite"));
        capa.setBlendMode(mezclaFromClip(codigo, &conEquivalente));
        if (!conEquivalente && visible)
            aproximadas.append(QStringLiteral("%1 (%2)").arg(nombre).arg(codigo));
        if (capas.entero(fila, QStringLiteral("LayerClip")) != 0 && visible)
            recortadas.append(nombre);
        capa.image() = pixels;
        document.layers().push_back(capa);
        ++decodificadas;
        return capa.id();
    };

    // La cadena de LayerNextIndex va de abajo hacia arriba, que es justo el orden
    // del mazo, así que se recorre directa: la carpeta y después sus hijos.
    QSet<qint64> vistas;
    std::function<void(qint64, qint64, int)> recorrer = [&](qint64 id, qint64 padre,
                                                             int profundidad) {
        for (qint64 actual = id; actual != 0; ) {
            const int f = capas.porMainId.value(actual, -1);
            if (f < 0) {
                avisos.append(QStringLiteral("Aviso: la cadena de capas pasa por %1, que "
                                             "no está en la tabla Layer.").arg(actual));
                return;
            }
            if (vistas.contains(actual)) {
                avisos.append(QStringLiteral("Aviso: la capa %1 aparece dos veces: el "
                                             "árbol tiene un ciclo.").arg(actual));
                return;
            }
            if (++contadas > kMaxCapas) {
                avisos.append(QStringLiteral("Aviso: el dibujo tiene más de %1 capas y se "
                                             "corta aquí.").arg(kMaxCapas));
                return;
            }
            const QVector<SqlValue> &fila = capas.filas[f];
            const qint64 siguiente = capas.entero(fila, QStringLiteral("LayerNextIndex"));
            const qint64 primerHijo = capas.entero(fila, QStringLiteral("LayerFirstChildIndex"));
            const bool esCarpeta = (capas.entero(fila, QStringLiteral("LayerFolder")) & 1) != 0;
            const bool visible = (capas.entero(fila, QStringLiteral("LayerVisibility")) & 1) != 0;
            const QString nombre = capas.texto(fila, QStringLiteral("LayerName"));

            qint64 idMazo = padre;
            if (esCarpeta) {
                Layer carpeta = Layer::folder(nombre.isEmpty() ? QStringLiteral("Carpeta")
                                                               : nombre);
                carpeta.setId(document.nextLayerId());
                carpeta.setParentId(padre);
                carpeta.setVisible(visible);
                document.layers().push_back(carpeta);
                idMazo = carpeta.id();
            } else {
                idMazo = ponerCapa(fila, padre);
            }
            if (idMazo != 0)
                idDeCapa.insert(actual, idMazo);
            if (siguiente == actual) {
                avisos.append(QStringLiteral("Aviso: la capa %1 se sigue a sí misma.")
                                  .arg(actual));
                return;
            }
            if (primerHijo != 0) {
                if (!esCarpeta) {
                    avisos.append(QStringLiteral("Aviso: «%1» no es carpeta y aun así "
                                                 "tiene capas dentro; se ignoran.")
                                      .arg(nombre));
                } else if (profundidad + 1 >= kMaxProfundidad) {
                    avisos.append(QStringLiteral("Aviso: las carpetas llegan a %1 de hondo "
                                                 "y se corta ahí.").arg(kMaxProfundidad));
                } else {
                    recorrer(primerHijo, idMazo, profundidad + 1);
                }
            }
            actual = siguiente;
        }
    };

    const int filaRaiz = capas.porMainId.value(raiz, -1);
    if (filaRaiz >= 0) {
        // La raíz es el contenedor de todo el dibujo, no una fila del mazo: sus
        // hijos salen directamente con padre 0.
        recorrer(capas.entero(capas.filas[filaRaiz],
                              QStringLiteral("LayerFirstChildIndex")), 0, 0);
    } else {
        avisos.append(QStringLiteral("Aviso: la raíz del dibujo (capa %1) no está en la "
                                     "tabla Layer.").arg(raiz));
    }

    if (decodificadas == 0)
        return cargarPreview(previews, document, nombreArchivo, ancho, alto, &avisos, error);

    if (algunaRecortada)
        avisos.append(QStringLiteral("Aviso: alguna capa es más grande que el lienzo y "
                                     "CLIP STUDIO guardaba dibujo fuera; esa parte se "
                                     "pierde."));

    // Una carpeta cuyas capas no se pudieron traer, o que en CLIP STUDIO ya estaba
    // vacía, sería una fila que no enseña nada en la lista de capas.
    for (int i = document.layers().size() - 1; i >= 0; --i) {
        if (document.layers()[i].isFolder() && document.blockEnd(i) == i + 1)
            document.layers().remove(i);
    }

    if (!recortadas.isEmpty())
        avisos.append(QStringLiteral("Aviso: %1 capa(s) recortan a la de abajo, y "
                                     "NaixStudioPaint no tiene recorte, así que se pintan "
                                     "solas: %2.")
                          .arg(recortadas.size()).arg(recortadas.join(QStringLiteral(", "))));
    if (!mascaras.isEmpty())
        avisos.append(QStringLiteral("Aviso: %1 capa(s) traen una máscara de opacidad que "
                                     "no se pudo aplicar, así que se ven sin ella: %2.")
                          .arg(mascaras.size()).arg(mascaras.join(QStringLiteral(", "))));
    if (!sinRaster.isEmpty())
        avisos.append(QStringLiteral("Aviso: %1 capa(s) no se importaron porque lo que "
                                     "guardan no es un ráster que este programa entienda: "
                                     "%2.")
                          .arg(sinRaster.size())
                          .arg(sinRaster.join(QStringLiteral(", "))));
    if (!aproximadas.isEmpty())
        avisos.append(QStringLiteral("Aviso: %1 capa(s) usan un modo de mezcla que "
                                     "NaixStudioPaint no tiene todavía y se han pintado "
                                     "como Normal: %2.")
                          .arg(aproximadas.size())
                          .arg(aproximadas.join(QStringLiteral(", "))));

    const int indiceActiva = document.layerIndexById(idDeCapa.value(activa, 0));
    document.setActiveLayer(indiceActiva >= 0 ? indiceActiva
                                              : document.layers().size() - 1);
    document.reparentOrphans();
    // Como al abrir un .nsp: la foto con la que nace todo documento no es un paso
    // de la animación, es el lienzo vacío de antes de importar.
    document.clearUndoHistory();

    if (!avisos.isEmpty() && error)
        *error = unirAvisos(avisos);
    return true;
}

} // namespace ClipReader

} // namespace nsp
