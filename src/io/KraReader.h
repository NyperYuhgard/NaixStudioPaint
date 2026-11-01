#pragma once

#include <QImage>
#include <QString>

namespace nsp {

class Document;

/// Carga experimental de archivos .kra de Krita.
///
/// Un .kra es un ZIP con un maindoc.xml (tamaño, nombre y lista de capas de
/// arriba abajo) y los píxeles de cada capa en un "tiled store": cabecera
/// ASCII con teselas de 64x64 en coords absolutas del lienzo, comprimidas con
/// LZF con estado (cada bloque puede referenciar la salida del tesela
/// anterior). Los píxeles son ARGB8 premultiplicado.
///
/// No convierte ni reemplaza el .kra: rellena un Document nuevo con las capas
/// decodificadas y cada uno se las arregla para guardarlo en .nsp después.
/// Si algo huele mal (colorspace raro, cabecera desconocida, cero capas
/// decodificadas) se cae al mergedimage.png que Krita deja dentro del ZIP:
/// siempre es un aplanado fiable.
namespace KraReader {

bool load(Document &document, const QString &path, QString *error = nullptr);

/// true si la extensión sugiere .kra (centraliza el criterio en un sitio).
bool isKraPath(const QString &path);

} // namespace KraReader

} // namespace nsp
