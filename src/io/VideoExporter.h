#pragma once

#include <QString>

#include <functional>

namespace nsp {

/// Encaja una secuencia de PNG en un MP4 llamando al ffmpeg del sistema. El
/// binario no se empaqueta con el programa: quien no lo tenga ve el aviso y se
/// lo instala, o le pone la ruta en Preferencias.
///
/// Los fotogramas entran a velocidad fija, uno por archivo, sin expandir las
/// exposiciones de la línea de tiempo.
class VideoExporter {
public:
    /// Se llama en el hilo de la UI con los fotogramas procesados y el total.
    using Progreso = std::function<void(int, int)>;
    /// Si devuelve true se mata el proceso y el archivo se queda a medias.
    using Cancelado = std::function<bool()>;

    /// La ruta que se puso a mano en las preferencias (vacía si no se puso).
    static QString configuredPath();
    static void setConfiguredPath(const QString &path);
    /// La configurada, si no la del PATH, si no los directorios de costumbre de
    /// Windows. Vacío cuando no aparece por ningún lado.
    static QString detect();
    static bool isAvailable();

    /// Codifica `dir`/`naix_%04d.png`, del `first` al `first + count - 1`, en
    /// `outPath`. Devuelve false con `error` en español si ffmpeg no arranca,
    /// si se cancela o si sale con código de error.
    static bool encode(const QString &ffmpeg, const QString &dir, int first, int count,
                       int fps, const QString &outPath, QString *error,
                       const Progreso &progreso = nullptr,
                       const Cancelado &cancelado = nullptr);
};

} // namespace nsp
