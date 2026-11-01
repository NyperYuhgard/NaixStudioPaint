#include "ui/MainWindow.h"
#include "ui/Icons.h"
#include "ui/PreferencesDialog.h"

#include <QApplication>
#include <QSurfaceFormat>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("NaixStudioPaint"));
    QApplication::setOrganizationName(QStringLiteral("Naix"));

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
