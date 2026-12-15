#include "ui/MainWindow.h"
#include "ui/Icons.h"
#include "ui/PreferencesDialog.h"

#include <QApplication>
#include <QByteArray>
#include <QIcon>
#include <QSurfaceFormat>

namespace {

void applyRenderBackend()
{
    const QString backend = nsp::PreferencesDialog::renderBackend();
    const QString gpuMode = nsp::PreferencesDialog::gpuOpenGLMode();

    if (backend == QStringLiteral("gpu")) {
        qputenv("NAIX_RENDER_BACKEND", QByteArrayLiteral("gpu"));
        qputenv("NAIX_GPU_MODE", gpuMode.toLatin1());

        if (gpuMode == QStringLiteral("software")) {
            // OpenGL "forzado": pedir a Qt/OpenGL stack software.
            // Nota: depende del stack disponible en el sistema.
            QApplication::setAttribute(Qt::AA_UseSoftwareOpenGL);
            qputenv("LIBGL_ALWAYS_SOFTWARE", QByteArrayLiteral("1"));
        } else {
            // OpenGL nativo/hardware.
            qunsetenv("LIBGL_ALWAYS_SOFTWARE");
        }
        return;
    }

    // CPU: camino raster por software (QWidget + QPainter), sin OpenGL.
    qputenv("NAIX_RENDER_BACKEND", QByteArrayLiteral("cpu"));
    qunsetenv("NAIX_GPU_MODE");
    qunsetenv("LIBGL_ALWAYS_SOFTWARE");
}

} // namespace

int main(int argc, char *argv[])
{
    applyRenderBackend();

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("NaixStudioPaint"));
    QApplication::setOrganizationName(QStringLiteral("Naix"));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/app/nyx.png")));

    // Soporte de alta resolución (DPI) y mesa de dibujo.
    QSurfaceFormat format;
    format.setSamples(4);
    QSurfaceFormat::setDefaultFormat(format);

    // Tema guardado en Preferencias (MainWindow::applyTheme lo completa).
    nsp::Icons::setTheme(nsp::PreferencesDialog::theme());

    nsp::MainWindow window;
    window.show();

    // Abrir un archivo pasado como argumento (CLI).
    const QStringList args = QApplication::arguments();
    for (int i = 1; i < args.size(); ++i) {
        const QString arg = args.at(i);
        if (!arg.startsWith(QStringLiteral("-"))) {
            window.openFile(arg);
            break;
        }
    }

    return app.exec();
}
