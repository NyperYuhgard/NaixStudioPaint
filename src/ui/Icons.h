#pragma once

#include <QHash>
#include <QIcon>
#include <QString>

namespace nsp {

/// Iconos de la interfaz.
///
/// Son SVG vivos embebidos en el recurso compilado (icons.qrc), en dos
/// variantes de tinta: ":/icons/light" (trazo oscuro, tema claro) y
/// ":/icons/dark" (trazo claro, tema oscuro). Qt los rasteriza por cuenta
/// propia a través del plugin de iconos SVG, en la resolución que pida cada
/// widget, así que no queda dibujo en tiempo de ejecución.
///
/// setTheme() cambia la variante y vacía la caché. Quien reconstruye sus
/// iconos después de un cambio de tema (MainWindow::applyTheme, la
/// superposición de papel) obtiene la versión correcta sin más. La excepción
/// es el menú radial, que siempre usa onDark(): su fondo es oscuro de serie.
namespace Icons {

inline QString &themeRef()
{
    static QString current = QStringLiteral("light");
    return current;
}

inline QHash<QString, QIcon> &cache()
{
    static QHash<QString, QIcon> icons;
    return icons;
}

inline void setTheme(const QString &theme)
{
    themeRef() = theme;
    cache().clear();
}

inline QIcon iconIn(const QString &theme, const QString &name)
{
    QHash<QString, QIcon> &icons = cache();
    const QString key = theme + QLatin1Char('/') + name;
    const auto it = icons.constFind(key);
    if (it != icons.constEnd())
        return it.value();

    const QString prefix = theme == QLatin1String("dark")
                               ? QStringLiteral(":/icons/dark/")
                               : QStringLiteral(":/icons/light/");
    const QIcon loaded(prefix + name + QStringLiteral(".svg"));
    icons.insert(key, loaded);
    return loaded;
}

inline QIcon icon(const QString &name)
{
    return iconIn(themeRef(), name);
}

/// Tinta clara, para dibujar sobre fondo oscuro. La rueda del menú contextual
/// es siempre oscura sea cual sea el tema, así que sus iconos no siguen a
/// setTheme().
inline QIcon onDark(const QString &name)
{
    return iconIn(QStringLiteral("dark"), name);
}

// Un accessor por icono; los sitios de uso quedan igual que antes.
inline QIcon brush() { return icon(QStringLiteral("brush")); }
inline QIcon eraser() { return icon(QStringLiteral("eraser")); }
inline QIcon fill() { return icon(QStringLiteral("fill")); }
inline QIcon select() { return icon(QStringLiteral("select")); }
inline QIcon eyedropper() { return icon(QStringLiteral("eyedropper")); }
inline QIcon hand() { return icon(QStringLiteral("hand")); }
inline QIcon zoomTool() { return icon(QStringLiteral("zoomTool")); }
inline QIcon gradient() { return icon(QStringLiteral("gradient")); }
inline QIcon magicWand() { return icon(QStringLiteral("magicWand")); }
inline QIcon smudge() { return icon(QStringLiteral("smudge")); }
inline QIcon lasso() { return icon(QStringLiteral("lasso")); }
inline QIcon liquify() { return icon(QStringLiteral("liquify")); }
inline QIcon pen() { return icon(QStringLiteral("pen")); }
inline QIcon cloneStamp() { return icon(QStringLiteral("cloneStamp")); }
inline QIcon move() { return icon(QStringLiteral("move")); }
inline QIcon text() { return icon(QStringLiteral("text")); }
inline QIcon symmetry() { return icon(QStringLiteral("symmetry")); }
inline QIcon perspective() { return icon(QStringLiteral("perspective")); }
inline QIcon zoomFit() { return icon(QStringLiteral("zoomFit")); }
inline QIcon zoomActual() { return icon(QStringLiteral("zoomActual")); }
inline QIcon exportPng() { return icon(QStringLiteral("exportPng")); }
inline QIcon exportGif() { return icon(QStringLiteral("exportGif")); }
inline QIcon exportVideo() { return icon(QStringLiteral("exportVideo")); }
inline QIcon imageFrame() { return icon(QStringLiteral("imageFrame")); }
inline QIcon paper() { return icon(QStringLiteral("paper")); }
inline QIcon lock() { return icon(QStringLiteral("lock")); }
inline QIcon unlock() { return icon(QStringLiteral("unlock")); }
inline QIcon folder() { return icon(QStringLiteral("folder")); }
inline QIcon folderAdd() { return icon(QStringLiteral("folderAdd")); }
inline QIcon layerRaster() { return icon(QStringLiteral("layerRaster")); }
inline QIcon layerAdd() { return icon(QStringLiteral("layerAdd")); }
inline QIcon layerDuplicate() { return icon(QStringLiteral("layerDuplicate")); }
inline QIcon layerDelete() { return icon(QStringLiteral("layerDelete")); }
inline QIcon layerUp() { return icon(QStringLiteral("layerUp")); }
inline QIcon layerDown() { return icon(QStringLiteral("layerDown")); }
inline QIcon mergeDown() { return icon(QStringLiteral("mergeDown")); }
inline QIcon eyeOpen() { return icon(QStringLiteral("eyeOpen")); }
inline QIcon eyeClosed() { return icon(QStringLiteral("eyeClosed")); }

// Línea de tiempo.
inline QIcon play() { return icon(QStringLiteral("play")); }
inline QIcon pause() { return icon(QStringLiteral("pause")); }
inline QIcon firstFrame() { return icon(QStringLiteral("first")); }
inline QIcon prevFrame() { return icon(QStringLiteral("prev")); }
inline QIcon nextFrame() { return icon(QStringLiteral("next")); }
inline QIcon lastFrame() { return icon(QStringLiteral("last")); }
inline QIcon frameAdd() { return icon(QStringLiteral("frameAdd")); }
inline QIcon frameDuplicate() { return icon(QStringLiteral("frameDuplicate")); }
inline QIcon frameClear() { return icon(QStringLiteral("frameClear")); }
inline QIcon frameDelete() { return icon(QStringLiteral("frameDelete")); }
inline QIcon onion() { return icon(QStringLiteral("onion")); }

} // namespace Icons

} // namespace nsp
