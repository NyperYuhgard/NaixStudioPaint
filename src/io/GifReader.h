#pragma once

#include <QString>
#include <QVector>

namespace nsp {

class Document;

/// Carga experimental de GIF animados.
///
/// Un GIF no trae capas: trae fotogramas ya recompuestos, con su paleta de 256
/// colores, su índice transparente y su modo de disposición. Cada fotograma
/// entra como una única capa con los píxeles aplanados, todas con el mismo `id`
/// —es la misma capa en otro momento, que es como entiende el resto del programa
/// los fotogramas de un documento animado.
///
/// Se decodifica el contenedor a mano, igual que se escribe: cabecera, tabla de
/// colores global o local, LZW con su cambio temprano de ancho, entrelazado y los
/// tres modos de disposición. No es capricho: `QMovie` en Qt 6.8 obliga a
/// recorrer los fotogramas desde el primero y aplasta la transparencia del GIF,
/// así que un sticker con el fondo hueco entraría pintado de negro.
///
/// El archivo no se toca: rellena un Document nuevo y el documento queda
/// huérfano, sin ruta, de modo que Guardar como propondrá un .nsp.
namespace GifReader {

/// true si la extensión sugiere .gif (centraliza el criterio en un sitio).
bool isGifPath(const QString &path);

/// Carga el GIF en `document`. Si `fps` no es nulo devuelve la velocidad con la
/// que los retardos del archivo se explican mejor, que es la que hay que ponerle
/// a la línea de tiempo. `error` recibe el motivo del fallo, o un aviso cuando
/// se carga pero con algo por el camino.
bool load(Document &document, const QString &path,
          QString *error = nullptr, int *fps = nullptr);

/// El fps de 1 a 60 con el que las centésimas del GIF se traducen a golpes de
/// reloj con menos error acumulado. `fpsActual` desempata.
int fpsConveniente(const QVector<int> &delayCs, int fpsActual);

} // namespace GifReader

} // namespace nsp
