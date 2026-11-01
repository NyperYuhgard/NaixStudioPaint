#include "io/VideoExporter.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>

using namespace nsp;

namespace {

const QString kFfmpegKey = QStringLiteral("ffmpeg/path");

/// El último `frame=` que aparece en un chorro de stderr: ffmpeg reescribe la
/// misma línea de progreso una y otra vez, así que la última es la verdadera.
int fotogramasHechos(const QByteArray &log)
{
    const int i = log.lastIndexOf(QByteArrayLiteral("frame="));
    if (i < 0)
        return -1;
    int n = i + 6;
    while (n < log.size() && (log[n] == ' ' || log[n] == '\t'))
        ++n;
    int valor = 0;
    bool visto = false;
    while (n < log.size() && log[n] >= '0' && log[n] <= '9') {
        valor = valor * 10 + (log[n] - '0');
        ++n;
        visto = true;
    }
    return visto ? valor : -1;
}

/// Lo último que soltó ffmpeg, recortado: es el aviso tal cual lo escribió su
/// autor y suele decir exactamente qué falta.
QString colaDelLog(const QByteArray &log)
{
    const QString todo = QString::fromUtf8(log).trimmed();
    return todo.size() <= 600 ? todo : todo.right(600);
}

} // namespace

QString VideoExporter::configuredPath()
{
    QSettings settings;
    return settings.value(kFfmpegKey).toString();
}

void VideoExporter::setConfiguredPath(const QString &path)
{
    QSettings settings;
    if (path.isEmpty())
        settings.remove(kFfmpegKey);
    else
        settings.setValue(kFfmpegKey, path);
}

QString VideoExporter::detect()
{
    const QString puesta = configuredPath();
    if (!puesta.isEmpty() && QFile::exists(puesta))
        return puesta;
    const QString delSistema = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (!delSistema.isEmpty())
        return delSistema;
    // En Windows se descarga suelto y casi nadie lo mete en el PATH.
    for (const QString &suelto : {QStringLiteral("C:/ffmpeg/bin"),
                                  QStringLiteral("C:/Program Files/ffmpeg/bin")}) {
        const QString candidato = QDir(suelto).filePath(QStringLiteral("ffmpeg.exe"));
        if (QFile::exists(candidato))
            return candidato;
    }
    return QString();
}

bool VideoExporter::isAvailable()
{
    return !detect().isEmpty();
}

bool VideoExporter::encode(const QString &ffmpeg, const QString &dir, int first, int count,
                           int fps, const QString &outPath, QString *error,
                           const Progreso &progreso, const Cancelado &cancelado)
{
    if (error)
        error->clear();
    if (ffmpeg.isEmpty() || !QFile::exists(ffmpeg)) {
        if (error)
            *error = QStringLiteral("No se encuentra ffmpeg.");
        return false;
    }
    if (count < 2) {
        if (error)
            *error = QStringLiteral("Hacen falta por lo menos dos fotogramas para un vídeo.");
        return false;
    }

    QStringList args;
    args << QStringLiteral("-hide_banner") << QStringLiteral("-y")
         << QStringLiteral("-framerate") << QString::number(qMax(1, fps))
         << QStringLiteral("-start_number") << QString::number(first)
         << QStringLiteral("-i") << QDir(dir).filePath(QStringLiteral("naix_%04d.png"))
         << QStringLiteral("-c:v") << QStringLiteral("libx264")
         << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p")
         // x264 no admite lados impares: se rellena un píxel a la derecha o
         // abajo en vez de fallar. Con lados pares el filtro no cambia nada.
         << QStringLiteral("-vf") << QStringLiteral("pad=ceil(iw/2)*2:ceil(ih/2)*2")
         << outPath;

    QProcess proc;
    proc.setProgram(ffmpeg);
    proc.setArguments(args);

    QByteArray log;
    int ultimo = -1;
    QObject::connect(&proc, &QProcess::readyReadStandardError, &proc, [&] {
        const QByteArray nuevo = proc.readAllStandardError();
        log += nuevo;
        // Se busca solo en lo recién llegado, y si no había nada se mira la
        // cola: el contador puede venir partido por la mitad entre dos lecturas.
        const int hecho = fotogramasHechos(nuevo) >= 0
            ? fotogramasHechos(nuevo)
            : fotogramasHechos(log.right(256));
        if (hecho >= 0 && hecho != ultimo) {
            ultimo = hecho;
            if (progreso)
                progreso(hecho, count);
        }
        if (log.size() > 65536)
            log = log.right(32768);
    });

    bool terminado = false;
    int codigo = -1;
    QString fallo;
    QObject::connect(&proc, &QProcess::finished, &proc, [&](int exitCode, QProcess::ExitStatus) {
        codigo = exitCode;
        terminado = true;
    });
    QObject::connect(&proc, &QProcess::errorOccurred, &proc, [&](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            fallo = QStringLiteral("ffmpeg no arranca: %1").arg(proc.errorString());
        terminado = true;
    });

    proc.start();
    if (!proc.waitForStarted(5000)) {
        proc.kill();
        if (error)
            *error = QStringLiteral("No se pudo arrancar %1.").arg(ffmpeg);
        return false;
    }

    // Sin meter ffmpeg en un hilo aparte: se bombea el bucle de eventos
    // esperando datos, que es lo que deja pintar el progreso y contestar al
    // botón de cancelar.
    while (!terminado) {
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 100);
        if (cancelado && cancelado()) {
            proc.kill();
            proc.waitForFinished(3000);
            if (error)
                *error = QStringLiteral("Cancelado.");
            return false;
        }
    }
    proc.waitForFinished(3000);
    log += proc.readAllStandardError();

    if (!fallo.isEmpty()) {
        if (error)
            *error = fallo;
        return false;
    }
    if (codigo != 0 || !QFile::exists(outPath)) {
        if (error) {
            const QString cola = colaDelLog(log);
            *error = cola.isEmpty()
                ? QStringLiteral("ffmpeg terminó con error.")
                : QStringLiteral("ffmpeg terminó con error:\n%1").arg(cola);
        }
        return false;
    }
    return true;
}
