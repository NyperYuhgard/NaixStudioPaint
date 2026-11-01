#include "io/GifWriter.h"

#include <QFile>
#include <QHash>

#include <cstring>

using namespace nsp;

namespace {

QByteArray le16(int v)
{
    const char b[2] = {char(v & 0xFF), char((v >> 8) & 0xFF)};
    return QByteArray(b, 2);
}

/// El flujo LZW del GIF va en subbloques precedidos por su longitud y la serie
/// se cierra con un bloque de tamaño cero.
QByteArray enSubbloques(const QByteArray &raw)
{
    QByteArray out;
    for (int i = 0; i < raw.size();) {
        const int n = qMin(255, raw.size() - i);
        out.append(char(n));
        out.append(raw.constData() + i, n);
        i += n;
    }
    out.append(char(0));
    return out;
}

/// Mete códigos de a pocos bits, de menos a más significativos.
class Bits {
public:
    void put(int code, int size)
    {
        m_acc |= quint32(code) << m_n;
        m_n += size;
        while (m_n >= 8) {
            m_out.append(char(m_acc & 0xFF));
            m_acc >>= 8;
            m_n -= 8;
        }
    }

    QByteArray flush()
    {
        if (m_n > 0) {
            m_out.append(char(m_acc & 0xFF));
            m_acc = 0;
            m_n = 0;
        }
        return m_out;
    }

private:
    quint32 m_acc = 0;
    int m_n = 0;
    QByteArray m_out;
};

} // namespace

QByteArray nsp::gifLzwEncode(const uchar *indices, int count, int minCodeSize)
{
    const int clear = 1 << minCodeSize;
    const int eoi = clear + 1;

    Bits bits;
    QHash<quint32, int> tabla;
    tabla.reserve(4096);
    int siguiente = eoi + 1;
    int ancho = minCodeSize + 1;

    bits.put(clear, ancho);

    int prefijo = count > 0 ? indices[0] : -1;
    for (int i = 1; i < count && prefijo >= 0; ++i) {
        const int c = indices[i];
        const quint32 clave = (quint32(prefijo) << 8) | quint8(c);
        const int conocido = tabla.value(clave, -1);
        if (conocido >= 0) {
            prefijo = conocido;
            continue;
        }
        bits.put(prefijo, ancho);
        if (siguiente < 4096) {
            // El ancho se adelanta un código respecto de lo que hace falta: el
            // que decodifica no aprende nada con el primer código después de un
            // CLEAR, así que su tabla va una entrada por detrás de la nuestra y
            // los dos tienen que cambiar de tamaño en el mismo punto del flujo.
            if (siguiente == (1 << ancho) && ancho < 12)
                ++ancho;
            tabla.insert(clave, siguiente);
            ++siguiente;
        } else {
            // Tabla llena: se limpia y se empieza de nuevo. Sin esto no hay
            // código que emitir y el decodificador se queda esperando.
            bits.put(clear, ancho);
            tabla.clear();
            siguiente = eoi + 1;
            ancho = minCodeSize + 1;
        }
        prefijo = c;
    }
    if (prefijo >= 0)
        bits.put(prefijo, ancho);
    bits.put(eoi, ancho);
    return enSubbloques(bits.flush());
}

GifWriter::GifWriter() = default;

GifWriter::~GifWriter()
{
    delete m_file;
}

bool GifWriter::writeBlock(const QByteArray &payload)
{
    if (m_file->write(payload) != payload.size()) {
        m_lastError = QStringLiteral("Se cortó la escritura de %1: %2")
                          .arg(m_file->fileName(), m_file->errorString());
        return false;
    }
    return true;
}

bool GifWriter::open(const QString &path, int width, int height, int loopCount)
{
    if (m_file)
        return false;
    if (width <= 0 || height <= 0 || width > 65535 || height > 65535) {
        m_lastError = QStringLiteral("El GIF no admite un lienzo de %1×%2").arg(width).arg(height);
        return false;
    }

    m_file = new QFile(path);
    if (!m_file->open(QIODevice::WriteOnly)) {
        m_lastError = QStringLiteral("No se pudo escribir %1: %2")
                          .arg(path, m_file->errorString());
        delete m_file;
        m_file = nullptr;
        return false;
    }

    m_width = width;
    m_height = height;
    m_frames = 0;

    QByteArray head;
    head.append("GIF89a", 6);
    head += le16(width) + le16(height);
    // Sin tabla de colores global: cada fotograma lleva la suya. Los tres bits
    // de resolución de color son los de la imagen de origen, ocho.
    head.append(char(0x70));
    head.append(char(0));
    head.append(char(0));
    // El bucle infinito es una extensión de aplicación que no es del formato,
    // pero es lo único que entienden los reproductores.
    QByteArray nets;
    nets.append(char(0x21));
    nets.append(char(0xFF));
    nets.append(char(11));
    nets.append("NETSCAPE2.0", 11);
    nets.append(char(3));
    nets.append(char(1));
    nets += le16(loopCount);
    nets.append(char(0));
    head += nets;

    if (!writeBlock(head)) {
        delete m_file;
        m_file = nullptr;
        return false;
    }
    return true;
}

bool GifWriter::addFrame(const QImage &image, int delayCs)
{
    if (!m_file) {
        m_lastError = QStringLiteral("El archivo no está abierto.");
        return false;
    }
    if (image.width() != m_width || image.height() != m_height) {
        m_lastError = QStringLiteral("El fotograma mide %1×%2 y el lienzo del GIF es %3×%4.")
                          .arg(image.width()).arg(image.height()).arg(m_width).arg(m_height);
        return false;
    }

    const QImage indexado = image.convertToFormat(QImage::Format_Indexed8, Qt::OrderedDither);
    const QVector<QRgb> tabla = indexado.colorTable();
    if (tabla.isEmpty() || tabla.size() > 256) {
        m_lastError = QStringLiteral("La paleta del fotograma no cabe en 256 colores.");
        return false;
    }

    int bits = 1;
    while ((1 << bits) < tabla.size())
        ++bits;
    bits = qMax(bits, 2);

    QByteArray bloque;
    // Extensión de control gráfico: disposición 1 (dejar puesto) y sin
    // transparencia. El retardo va en centésimas.
    bloque.append(char(0x21));
    bloque.append(char(0xF9));
    bloque.append(char(4));
    bloque.append(char(1 << 2));
    bloque += le16(qBound(1, delayCs, 65535));
    bloque.append(char(0));
    bloque.append(char(0));

    bloque.append(char(0x2C));
    bloque += le16(0) + le16(0) + le16(m_width) + le16(m_height);
    bloque.append(char(0x80 | (bits - 1)));

    QByteArray palette;
    palette.reserve(3 * (1 << bits));
    for (int i = 0; i < (1 << bits); ++i) {
        const QRgb c = i < tabla.size() ? tabla[i] : qRgb(0, 0, 0);
        palette.append(char(qRed(c)));
        palette.append(char(qGreen(c)));
        palette.append(char(qBlue(c)));
    }
    bloque += palette;

    QByteArray indices;
    indices.resize(m_width * m_height);
    for (int y = 0; y < m_height; ++y)
        memcpy(indices.data() + y * m_width, indexado.constScanLine(y), m_width);
    bloque.append(char(bits));
    bloque += gifLzwEncode(reinterpret_cast<const uchar *>(indices.constData()),
                           indices.size(), bits);

    if (!writeBlock(bloque))
        return false;
    ++m_frames;
    return true;
}

bool GifWriter::finish()
{
    if (!m_file)
        return false;
    bool ok = true;
    if (m_frames == 0) {
        m_lastError = QStringLiteral("El GIF se quedó sin fotogramas.");
        ok = false;
    } else if (!writeBlock(QByteArray(1, char(0x3B))))
        ok = false;
    m_file->close();
    delete m_file;
    m_file = nullptr;
    return ok;
}
