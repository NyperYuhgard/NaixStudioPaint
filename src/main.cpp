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
    QString backend = nsp::PreferencesDialog::renderBackend();
    QString gpuMode = nsp::PreferencesDialog::gpuOpenGLMode();

    // Overrides por entorno (útiles para recuperar si GPU no abre en un equipo).
    const QByteArray envBackend = qgetenv("NAIX_RENDER_BACKEND_OVERRIDE");
    if (!envBackend.isEmpty())
        backend = QString::fromLatin1(envBackend);
    const QByteArray envMode = qgetenv("NAIX_GPU_MODE_OVERRIDE");
    if (!envMode.isEmpty())
        gpuMode = QString::fromLatin1(envMode);

    if (backend == QStringLiteral("gpu")) {
        qputenv("NAIX_RENDER_BACKEND", QByteArrayLiteral("gpu"));
        qputenv("NAIX_GPU_MODE", gpuMode.toLatin1());
        QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);

        if (gpuMode == QStringLiteral("software")) {
#if defined(Q_OS_LINUX) || defined(__linux__)
            // OpenGL "forzado" por software (solo Linux): útil para pruebas.
            QApplication::setAttribute(Qt::AA_UseSoftwareOpenGL);
            qputenv("LIBGL_ALWAYS_SOFTWARE", QByteArrayLiteral("1"));
#else
            // No disponible fuera de Linux.
            gpuMode = QStringLiteral("native");
            qputenv("NAIX_GPU_MODE", QByteArrayLiteral("native"));
            qunsetenv("LIBGL_ALWAYS_SOFTWARE");
#endif
        } else {
            // OpenGL nativo/hardware.
            qunsetenv("LIBGL_ALWAYS_SOFTWARE");
        }
        return;
    }

    // CPU: camino raster por software (QWidget + QPainter), sin OpenGL.
    qputenv("NAIX_RENDER_BACKEND", QByteArrayLiteral("cpu"));
    qputenv("NAIX_GPU_MODE", gpuMode.toLatin1());
    qunsetenv("LIBGL_ALWAYS_SOFTWARE");
}

} // namespace

int main(int argc, char *argv[])
{
    // Debe ir antes de leer QSettings (applyRenderBackend) para usar el mismo
    // archivo de configuración que el diálogo de Preferencias.
    QCoreApplication::setOrganizationName(QStringLiteral("Naix"));
    QCoreApplication::setApplicationName(QStringLiteral("NaixStudioPaint"));

    applyRenderBackend();

    QApplication app(argc, argv);
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/app/nyx.png")));

    // Formato por defecto. En GPU usamos OpenGL lo más básico posible;
    // en CPU dejamos la configuración previa (el canvas es QWidget raster).
    QSurfaceFormat format;
    if (nsp::PreferencesDialog::renderBackend() == QStringLiteral("gpu")) {
        format.setSamples(0);
        format.setSwapBehavior(QSurfaceFormat::DoubleBuffer);
    } else {
        format.setSamples(4);
    }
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
