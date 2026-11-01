#pragma once

#include <QString>

namespace nsp {

class Document;

/// Guardado/carga del formato `.nsp` (NaixStudioPaint).
///
/// Hay dos formatos en la wild, y `load` los distingue solo con mirar los dos
/// primeros bytes del archivo:
///
///   * versión 1 — un único JSON con `magic` "NSPAINT" y cada capa como PNG en
///     base64 dentro de la clave `data`. Legible a mano, pero con las capas ya
///     duplicadas en memoria al abrir y un archivo que crece muchísimo en
///     cuanto hay muchas capas o fotogramas.
///   * versión 2 — un ZIP (ver `ZipArchive`) con `project.json` y un PNG por
///     capa en `images/<indice>.png`:
///
///     {
///       "magic": "NSPAINT", "version": 2,
///       "width": 1920, "height": 1080, "name": "...",
///       "background": "#aarrggbb", "activeLayer": 0,
///       "layers": [ { "name": "...", "opacity": 1.0, "visible": true,
///                     "blendMode": 0, "locked": false, "offset": [0, 0],
///                     "id": 3, "parent": 2, "folder": true,
///                     "tag": "#aarrggbb", "image": "images/0.png" } ]
///     }
///
/// `id` y `parent` son lo que sostiene el árbol de carpetas: el vector de
/// capas del documento es el árbol ya aplanado, así que con el orden de las
/// entradas y el identificador del grupo el árbol se reconstruye solo. `folder`
/// y `tag` solo se escriben cuando tocan; `image` nunca en una carpeta.
///
/// La selección se guarda igual en las dos versiones: un rectángulo en
/// `selection`, o su caja más una máscara en `selectionMask`.
///
/// Se escribe siempre en la 2; la 1 se sigue leyendo, así que los proyectos
/// guardados antes del cambio no se pierden. El índice de la capa dentro del
/// array es lo que nombra a su PNG, por lo que el orden de `layers` es parte
/// del archivo.
namespace ProjectIO {

bool save(const Document &document, const QString &path, QString *error = nullptr);
bool load(Document &document, const QString &path, QString *error = nullptr);

} // namespace ProjectIO

} // namespace nsp
