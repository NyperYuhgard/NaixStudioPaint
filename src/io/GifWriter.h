#pragma once

#include <QByteArray>
#include <QImage>
#include <QString>

class QFile;

namespace nsp {

/// Un GIF animado escrito a mano: cabecera, un bloque de Netscape para el bucle
/// y un fotograma completo por vuelta, con su tabla de colores local y su flujo
/// LZW. No hay transparencia ni fotogramas diferenciales —cada uno lleva la
/// imagen entera—, que es lo que hace falta para un bucle de animación y lo que
/// menos sitios tiene donde romperse.
///
/// La paleta la resuelve Qt: cada fotograma se cuantiza a 256 colores con
/// tramado de orden y de ahí sale su tabla. Dos fotogramas pueden tener paletas
/// distintas, por eso la tabla es local.
///
/// `open()` / `addFrame()` / `finish()`, en ese orden. Si algo falla queda
/// `lastError()` y el archivo se cierra sin escribir el bloque final, así que
/// el resultado no se puede abrir: mejor eso que un GIF a medias que se vea
/// entero y esté roto.
class GifWriter {
public:
    GifWriter();
    ~GifWriter();

    GifWriter(const GifWriter &) = delete;
    GifWriter &operator=(const GifWriter &) = delete;

    /// Crea `path` y escribe la cabecera. `loopCount` 0 = para siempre.
    bool open(const QString &path, int width, int height, int loopCount = 0);

    /// `delayCs` son centésimas de segundo, la unidad del formato. La imagen ha
    /// de tener el tamaño del lienzo lógico y venir ya compuesta sobre el fondo
    /// que se quiera ver: el formato no sabe de alfas.
    bool addFrame(const QImage &image, int delayCs);

    /// Escribe el terminador. Devuelve false si no se pudo escribir.
    bool finish();

    QString lastError() const { return m_lastError; }

private:
    bool writeBlock(const QByteArray &payload);

    QFile *m_file = nullptr;
    int m_width = 0;
    int m_height = 0;
    int m_frames = 0;
    QString m_lastError;
};

/// Codifica índices de paleta en el LZW del GIF (con el cambio de tamaño de
/// código por delante, como pide el formato) y devuelve el flujo ya partido en
/// subbloques de a 255 bytes.
QByteArray gifLzwEncode(const uchar *indices, int count, int minCodeSize);

} // namespace nsp
