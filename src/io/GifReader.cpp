#include "io/GifReader.h"

#include "core/Document.h"
#include "core/Layer.h"

#include <QColor>
#include <QFile>
#include <QFileInfo>
#include <QImage>

#include <cmath>
#include <cstring>
#include <limits>

namespace nsp {

namespace {

/// Los topes del importador. Un fotograma ocupa el lienzo entero en ARGB32, así
/// que lo que de verdad gasta es fotogramas × lado × lado × 4; los dos límites
/// se comprueban contra la cabecera, antes de decodificar nada, para que un GIF
/// de mil vueltas no llegue a pedir memoria.
constexpr int kMaxFotogramas = 300;
constexpr qint64 kMaxBytes = 250LL * 1024 * 1024;
constexpr qint64 kMaxArchivo = 64LL * 1024 * 1024;

int le16(const uchar *d)
{
    return int(d[0]) | (int(d[1]) << 8);
}

/// Un fotograma tal y como lo trae el archivo: su caja dentro del lienzo
/// lógico, sus índices de paleta ya descomprimidos y lo que hay que saber para
/// recomponerlos.
struct Pedazo
{
    QRect caja;
    QByteArray indices;
    QRgb paleta[256] = {};
    int entradas = 0;
    int transparente = -1;
    int disposicion = 0;
    bool entrelazado = false;
    int retardoCs = 10;
};

/// La fila del lienzo a la que va a parar la fila `r` de un fotograma
/// entrelazado: cuatro pasadas de 8, 8, 4 y 2 filas de altura.
int filaEntrelazada(int r, int alto)
{
    if (r < (alto + 7) / 8)
        return r * 8;
    r -= (alto + 7) / 8;
    if (r < (alto + 3) / 8)
        return 4 + r * 8;
    r -= (alto + 3) / 8;
    if (r < (alto + 1) / 4)
        return 2 + r * 4;
    r -= (alto + 1) / 4;
    return 1 + r * 2;
}

/// El LZW del GIF. Los códigos son de ancho variable —empieza en
/// `minCodeSize` + 1 bits— y van llenando el byte de abajo hacia arriba. Hay
/// código de limpieza, código de fin, y el caso ese en que el código recibido
/// todavía no está en la tabla del que decodifica porque la suya va una entrada
/// por detrás de la del que escribe.
///
/// El ancho se ensancha cuando la entrada que se acaba de añadir llega a
/// `1 << ancho`. Es la misma cuenta inversa al cambio temprano del que escribe
/// (ver `GifWriter`); si se desplaza un paso, los primeros píxeles salen bien y
/// el resto se convierte en ruido.
bool desenLzw(const QByteArray &flujo, int minCodeSize, int esperado,
             QByteArray &salida, QString *error)
{
    const uchar *datos = reinterpret_cast<const uchar *>(flujo.constData());
    const int largo = flujo.size();
    const int claro = 1 << minCodeSize;
    const int fin = claro + 1;

    quint16 prefijo[4096];
    uchar sufijo[4096];
    uchar cabeza[4096];
    int siguiente = fin + 1;
    int ancho = minCodeSize + 1;
    int anterior = -1;

    int pos = 0;
    quint32 reserva = 0;
    int bits = 0;
    auto codigoSiguiente = [&](int n) -> int {
        while (bits < n && pos < largo) {
            reserva |= quint32(datos[pos++]) << bits;
            bits += 8;
        }
        if (bits < n)
            return -1;
        const int c = int(reserva & ((1u << n) - 1));
        reserva >>= n;
        bits -= n;
        return c;
    };

    auto primeraLetra = [&](int codigo) -> uchar {
        return codigo > fin ? cabeza[codigo] : uchar(codigo);
    };

    // Vuelca la cadena de un código recorriendo los prefijos al revés.
    auto volcar = [&](int codigo, QByteArray &fuera) -> bool {
        uchar pila[4096];
        int n = 0;
        int c = codigo;
        while (c > fin) {
            if (n >= 4096 || c >= siguiente)
                return false;
            pila[n++] = sufijo[c];
            c = prefijo[c];
        }
        if (c > claro)
            return false;
        pila[n++] = uchar(c);
        for (int i = n - 1; i >= 0; --i)
            fuera.append(char(pila[i]));
        return true;
    };

    salida.clear();
    salida.reserve(esperado);
    for (;;) {
        const int codigo = codigoSiguiente(ancho);
        if (codigo < 0 || codigo == fin)
            break;
        if (codigo == claro) {
            siguiente = fin + 1;
            ancho = minCodeSize + 1;
            anterior = -1;
            continue;
        }
        if (anterior < 0) {
            // El primero después de limpiar es un literal: no hay nada que
            // añadir a la tabla.
            if (codigo >= siguiente || !volcar(codigo, salida))
                break;
            anterior = codigo;
            continue;
        }
        if (codigo > siguiente) {
            if (error)
                *error = QStringLiteral("el GIF trae un código LZW (%1) que no puede existir a estas alturas (%2).")
                             .arg(codigo).arg(siguiente);
            return false;
        }
        const bool pendiente = codigo == siguiente;
        if (!volcar(pendiente ? anterior : codigo, salida))
            return false;
        const uchar primera = primeraLetra(pendiente ? anterior : codigo);
        if (pendiente)
            salida.append(char(primera));
        if (siguiente < 4096) {
            prefijo[siguiente] = quint16(anterior);
            sufijo[siguiente] = primera;
            cabeza[siguiente] = primeraLetra(anterior);
            ++siguiente;
            if (siguiente == (1 << ancho) && ancho < 12)
                ++ancho;
        }
        anterior = codigo;
        if (salida.size() >= esperado)
            break;
    }

    if (salida.size() != esperado) {
        if (error)
            *error = QStringLiteral("el flujo LZW de un fotograma trae %1 índices y su caja pide %2.")
                         .arg(salida.size()).arg(esperado);
        return false;
    }
    return true;
}

/// Recorre el contenedor y saca los pedazos. Rechaza lo que no cuadre: un GIF
/// puede venir truncado, con una caja que se sale del lienzo o con una tabla de
/// colores más pequeña que los índices que la miran.
bool leeBloques(const QByteArray &datos, int &ancho, int &alto,
                QVector<Pedazo> &pedazos, QString &error, QString &aviso)
{
    const uchar *f = reinterpret_cast<const uchar *>(datos.constData());
    const int n = datos.size();
    if (n < 14) {
        error = QStringLiteral("el archivo es más corto que la cabecera de un GIF.");
        return false;
    }
    const QByteArray firma = datos.left(6);
    if (firma != QByteArray("GIF87a") && firma != QByteArray("GIF89a")) {
        error = QStringLiteral("la firma no es GIF87a ni GIF89a («%1»).").arg(QString::fromLatin1(firma));
        return false;
    }
    ancho = le16(f + 6);
    alto = le16(f + 8);
    if (ancho < 1 || alto < 1 || ancho > 8192 || alto > 8192) {
        error = QStringLiteral("el lienzo lógico mide %1×%2, y eso no es un GIF.").arg(ancho).arg(alto);
        return false;
    }
    const uchar ajustadaLsd = f[10];
    QRgb tablaGlobal[256] = {};
    int entradasGlobal = 0;
    int i = 13;
    if (ajustadaLsd & 0x80) {
        entradasGlobal = 1 << ((ajustadaLsd & 0x07) + 1);
        if (i + 3 * entradasGlobal > n) {
            error = QStringLiteral("la tabla de colores global se sale del archivo.");
            return false;
        }
        for (int e = 0; e < entradasGlobal; ++e)
            tablaGlobal[e] = qRgb(f[i + e * 3], f[i + e * 3 + 1], f[i + e * 3 + 2]);
        i += 3 * entradasGlobal;
    }

    // La extensión de control va delante del descriptor de imagen al que
    // pertenece; se guarda hasta que toca repartirla.
    int retardoCs = 10;
    int disposicion = 0;
    int transparente = -1;
    bool acabado = false;
    qint64 acumulado = 0;

    while (i < n) {
        const uchar marca = f[i++];
        if (marca == 0x3B) {
            acabado = true;
            break;
        }
        if (marca == 0x21) {
            if (i + 1 >= n)
                break;
            const uchar tipo = f[i++];
            const int primero = f[i++];
            if (tipo == 0xF9 && primero >= 4 && i + 3 < n) {
                disposicion = (f[i] >> 2) & 0x07;
                retardoCs = le16(f + i + 1);
                transparente = (f[i] & 0x01) ? int(f[i + 3]) : -1;
            }
            i += primero;
            while (i < n) {
                const int largo = f[i++];
                if (largo == 0)
                    break;
                i += largo;
            }
            continue;
        }
        if (marca != 0x2C) {
            error = QStringLiteral("byte suelto (%1) donde iba un descriptor de imagen.").arg(int(marca));
            return false;
        }
        if (i + 9 > n) {
            error = QStringLiteral("el descriptor de imagen está truncado.");
            return false;
        }
        Pedazo pedazo;
        pedazo.caja = QRect(le16(f + i), le16(f + i + 2), le16(f + i + 4), le16(f + i + 6));
        const uchar ajustada = f[i + 8];
        i += 9;
        pedazo.entrelazado = (ajustada & 0x40) != 0;
        pedazo.retardoCs = retardoCs;
        pedazo.disposicion = disposicion;
        pedazo.transparente = transparente;

        int entradas = entradasGlobal;
        memcpy(pedazo.paleta, tablaGlobal, sizeof(tablaGlobal));
        if (ajustada & 0x80) {
            entradas = 1 << ((ajustada & 0x07) + 1);
            if (i + 3 * entradas > n) {
                error = QStringLiteral("la tabla de colores local se sale del archivo.");
                return false;
            }
            for (int e = 0; e < entradas; ++e)
                pedazo.paleta[e] = qRgb(f[i + e * 3], f[i + e * 3 + 1], f[i + e * 3 + 2]);
            i += 3 * entradas;
        }
        pedazo.entradas = entradas;
        if (pedazo.transparente >= entradas)
            pedazo.transparente = -1;

        if (pedazo.caja.width() < 1 || pedazo.caja.height() < 1
            || pedazo.caja.width() > 8192 || pedazo.caja.height() > 8192) {
            error = QStringLiteral("un fotograma mide %1×%2.")
                        .arg(pedazo.caja.width()).arg(pedazo.caja.height());
            return false;
        }

        if (i >= n) {
            error = QStringLiteral("el fotograma no trae tamaño de código LZW.");
            return false;
        }
        const int minCodeSize = f[i++];
        if (minCodeSize < 2 || minCodeSize > 12) {
            error = QStringLiteral("el tamaño de código LZW es %1, y va entre 2 y 12.").arg(minCodeSize);
            return false;
        }
        QByteArray flujo;
        while (i < n) {
            const int largo = f[i++];
            if (largo == 0)
                break;
            if (i + largo > n) {
                error = QStringLiteral("el flujo LZW se acaba en mitad de un bloque.");
                return false;
            }
            flujo.append(datos.constData() + i, largo);
            i += largo;
        }
        if (pedazos.size() >= kMaxFotogramas) {
            error = QStringLiteral("el GIF trae más de %1 fotogramas; este importador se para ahí.")
                        .arg(kMaxFotogramas);
            return false;
        }
        // Los índices sueltos son una cuarta parte de lo que ocupará el
        // documento, así que el mismo tope de memoria se puede exigir ya: antes
        // de descomprimir, que es cuando todavía no se ha reservado nada.
        if (acumulado + qint64(pedazo.caja.width()) * pedazo.caja.height() > kMaxBytes / 4) {
            error = QStringLiteral("%1 fotogramas de %2×%3 piden más de %4 MB; este importador se para ahí.")
                        .arg(pedazos.size() + 1).arg(pedazo.caja.width()).arg(pedazo.caja.height())
                        .arg(kMaxBytes / (1024 * 1024));
            return false;
        }
        acumulado += qint64(pedazo.caja.width()) * pedazo.caja.height();

        if (!desenLzw(flujo, minCodeSize, pedazo.caja.width() * pedazo.caja.height(),
                      pedazo.indices, &error))
            return false;
        pedazos.append(pedazo);
        retardoCs = 10;
        disposicion = 0;
        transparente = -1;
    }

    if (pedazos.isEmpty()) {
        error = QStringLiteral("el GIF no trae ningún fotograma decible.");
        return false;
    }
    if (!acabado) {
        // El archivo se corta antes del bloque final. Se importa lo que haya,
        // que suele ser todo menos el último fotograma o dos.
        aviso = QStringLiteral("Aviso: el GIF termina sin el bloque final; se han importado %1 fotogramas.")
                    .arg(pedazos.size());
    }
    return true;
}

/// Recompose los pedazos en el lienzo, fotograma a fotograma, respetando la
/// disposición de cada uno. Devuelve una imagen del tamaño del lienzo por
/// fotograma, que es lo que espera el documento.
bool recompone(const QVector<Pedazo> &pedazos, int ancho, int alto,
               QVector<QImage> &cuadros)
{
    QImage lienzo(ancho, alto, QImage::Format_ARGB32_Premultiplied);
    lienzo.fill(Qt::transparent);

    for (const Pedazo &p : pedazos) {
        QImage antes;
        if (p.disposicion == 3)
            antes = lienzo.copy();

        const uchar *indices = reinterpret_cast<const uchar *>(p.indices.constData());
        int k = 0;
        for (int r = 0; r < p.caja.height(); ++r) {
            const int fila = p.entrelazado ? filaEntrelazada(r, p.caja.height()) : r;
            const int y = p.caja.top() + fila;
            if (y < 0 || y >= alto) {
                k += p.caja.width();
                continue;
            }
            QRgb *dest = reinterpret_cast<QRgb *>(lienzo.scanLine(y));
            for (int c = 0; c < p.caja.width(); ++c) {
                const int x = p.caja.left() + c;
                const uchar indice = indices[k++];
                if (x < 0 || x >= ancho)
                    continue;
                // El índice transparente no pisa: con la disposición 0 y 1 lo
                // que había debajo es lo que se tiene que ver, y borrarlo
                // dejaría el hueco hasta el fondo del documento. Un índice que
                // no existe en la tabla se trata igual.
                if (int(indice) == p.transparente || int(indice) >= p.entradas)
                    continue;
                dest[x] = p.paleta[indice];
            }
        }

        cuadros.append(lienzo.copy());

        if (p.disposicion == 2) {
            // Hueco por donde pasaba la caja: ARGB32_premultiplicado y cero
            // bytes es transpariencia pura, así que borrar la fila a machamartillo
            // es exactamente lo que pide la disposición 2. Ojo al `<=`: en
            // QRect `bottom()` es la última fila, no la siguiente.
            const QRect hueco = p.caja.intersected(QRect(0, 0, ancho, alto));
            for (int y = hueco.top(); y <= hueco.bottom(); ++y)
                memset(lienzo.scanLine(y) + hueco.left() * 4, 0, size_t(hueco.width()) * 4);
        } else if (p.disposicion == 3 && !antes.isNull()) {
            lienzo = antes;
        }
        // Disposición 0 y 1: lo que se pintó se queda puesto para el siguiente.
    }
    return !cuadros.isEmpty();
}

} // namespace

namespace GifReader {

bool isGifPath(const QString &path)
{
    return path.endsWith(QStringLiteral(".gif"), Qt::CaseInsensitive);
}

int fpsConveniente(const QVector<int> &delayCs, int fpsActual)
{
    // Cada retardo se convierte a golpes enteros; se busca el fps de 1 a 60 con
    // el que la suma de lo que se pierde por el camino sea menor. Con el
    // empate decide la velocidad que el usuario ya tenía puesta.
    int mejor = qBound(1, fpsActual, 60);
    qreal peorError = std::numeric_limits<qreal>::infinity();
    for (int f = 1; f <= 60; ++f) {
        qreal error = 0.0;
        for (const int cs : delayCs) {
            const int golpes = qMax(1, int(std::lround(cs * f / 100.0)));
            error += std::fabs(cs / 100.0 - golpes / double(f));
            if (error > peorError)
                break;
        }
        const bool gana = error < peorError - 1e-6
                          || (std::fabs(error - peorError) <= 1e-6
                              && std::fabs(f - fpsActual) < std::fabs(mejor - fpsActual));
        if (gana) {
            peorError = error;
            mejor = f;
        }
    }
    return mejor;
}

bool load(Document &document, const QString &path, QString *error, int *fps)
{
    QString motivo;
    QFile archivo(path);
    if (!archivo.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("no se pudo abrir %1.").arg(path);
        return false;
    }
    if (archivo.size() > kMaxArchivo) {
        if (error)
            *error = QStringLiteral("el archivo pesa %1 MB y este importador llega hasta %2.")
                         .arg(archivo.size() / (1024 * 1024)).arg(kMaxArchivo / (1024 * 1024));
        return false;
    }
    const QByteArray datos = archivo.readAll();
    archivo.close();

    int ancho = 0;
    int alto = 0;
    QVector<Pedazo> pedazos;
    QString aviso;
    if (!leeBloques(datos, ancho, alto, pedazos, motivo, aviso)) {
        if (error)
            *error = motivo;
        return false;
    }

    QVector<int> retardos;
    retardos.reserve(pedazos.size());
    for (const Pedazo &p : pedazos)
        retardos.append(qMax(1, p.retardoCs));
    const int velocidad = fpsConveniente(retardos, 12);
    if (fps)
        *fps = velocidad;

    QVector<QImage> cuadros;
    if (!recompone(pedazos, ancho, alto, cuadros)) {
        if (error)
            *error = QStringLiteral("no se ha podido recomponer ningún fotograma.");
        return false;
    }

    document = Document(ancho, alto, QFileInfo(path).completeBaseName());

    // Una capa por fotograma con el MISMO id: la lista de capas sobrevive a los
    // cambios de fotograma por identificador, y un GIF no trae más estructura
    // que la imagen de cada vuelta.
    const qint64 id = document.nextLayerId();
    QVector<Layer> cuaderno;
    for (int f = 0; f < cuadros.size(); ++f) {
        Layer capa(ancho, alto, QStringLiteral("GIF"));
        capa.setId(id);
        capa.image() = cuadros.at(f);
        cuaderno.clear();
        cuaderno.append(capa);
        const int golpes = qMax(1, int(std::lround(retardos.at(f) * velocidad / 100.0)));
        if (f == 0)
            document.setLoadedFrame(cuaderno, golpes);
        else
            document.appendLoadedFrame(cuaderno, golpes);
    }
    document.reserveId(id);

    // El documento que acaba de nacer ya trae una foto en el historial: la del
    // constructor con el lienzo vacío. Al volver atrás desde un GIF recién
    // abierto no debe quedar un mazo en blanco, sino nada que deshacer.
    document.clearUndoHistory();

    // Un GIF truncado se importa hasta donde dé, pero hay que decirlo: el
    // mismo sitio por el que llega el motivo de un fallo trae el aviso.
    if (error && !aviso.isEmpty())
        *error = aviso;
    return true;
}

} // namespace GifReader

} // namespace nsp
