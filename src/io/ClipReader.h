#pragma once

#include <QHash>
#include <QPair>
#include <QString>
#include <QVector>

namespace nsp {

class Document;

/// Carga experimental de archivos .clip de CLIP STUDIO PAINT.
///
/// Un .clip es un contenedor de chunks (`CSFCHUNK`) donde la descripción del
/// dibujo vive en una base de datos SQLite empotrada SIN alinear a página, y los
/// píxeles de cada capa en chunks externos: mosaicos de 256x256 comprimidos con
/// zlib, con el plano de alfa delante y luego B, G, R, X.
///
/// Las capas de trazos no guardan píxeles, guardan el trazo: sus registros viven
/// en otro chunk externo y se rasterizan aquí, con el pincel aproximado que
/// describe el lector de referencia (punta redonda, grosor nominal del pincel por
/// la media de los factores de presión, curva cuadrática o cúbica según los
/// puntos de control de cada registro).
///
/// No convierte ni reemplaza el .clip: rellena un Document nuevo con las capas
/// decodificadas y cada una se las arregla para guardarlo en .nsp después. Lo
/// que el modelo no tiene (recortar capas, máscaras sin aplicar, modos de mezcla
/// que no existen aquí, capas de texto) se deja de lado y se avisa; si el árbol
/// o los mosaicos fallan, se cae al PNG aplanado que CLIP STUDIO guarda en la
/// tabla CanvasPreview, que siempre es un rescate fiable.
namespace ClipReader {

bool load(Document &document, const QString &path, QString *error = nullptr);

/// true si la extensión sugiere .clip (centraliza el criterio en un sitio).
bool isClipPath(const QString &path);

/// El esqueleto del contenedor, separado de `load` porque el arnés lo comprueba
/// contra las cifras medidas a mano sobre un archivo de verdad.
struct Contenedor
{
    QVector<QPair<QString, qint64>> chunks;   // etiqueta y bytes de su payload
    /// id de externo -> (principio del cuerpo, bytes), tal y como los escribe
    /// la columna ExternalChunk.Offset.
    QHash<QString, QPair<qint64, qint64>> externos;
    qint64 offsetSqlite = 0;   // payload de CHNKSQLi, que es la base entera
    qint64 bytesSqlite = 0;
    QStringList avisos;
};

/// Lee el esqueleto sobre un buffer ya cargado. `base` no se posee.
bool leerContenedor(const uchar *base, qint64 bytes, Contenedor *salida, QString *error);

} // namespace ClipReader

} // namespace nsp
