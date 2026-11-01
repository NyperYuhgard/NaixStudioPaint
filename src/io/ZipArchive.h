#pragma once

#include <miniz/miniz.h>

#include <QByteArray>
#include <QString>

#include <cstring>

namespace nsp {

/// Un archivo ZIP, para leer los proyectos de Krita y para escribir los
/// `.nsp`, que desde la versión 2 son un ZIP con `project.json` y un PNG por
/// capa. Se apoya en el miniz embebido de `third_party/`, así que el proyecto
/// sigue sin enlazar librerías del sistema.
///
/// Un objeto, un archivo abierto. El destructor cierra lo que quede abierto:
/// si se estaba escribiendo y no se llamó a finish(), el archivo parcial se
/// descartará y no hay nada que cerrar de más.
class ZipArchive {
public:
    ZipArchive() { memset(&m_zip, 0, sizeof(m_zip)); }
    ZipArchive(const ZipArchive &) = delete;
    ZipArchive &operator=(const ZipArchive &) = delete;
    ~ZipArchive();

    /// true si el principio del archivo lleva la firma local de un ZIP ("PK").
    /// Sirve para distinguir un `.nsp` viejo (JSON a pelo) de uno nuevo.
    static bool looksLikeZip(const QByteArray &head);

    bool openForRead(const QString &path);
    /// Las dos de lectura no son `const`: miniz mueve estado interno del
    /// archivo al buscar y extraer.
    bool has(const QString &name);
    /// Vacío si la entrada no está o está dañada.
    QByteArray read(const QString &name);

    /// Crea `path` para escribir. Nada llega al disco hasta finish().
    bool openForWrite(const QString &path);
    /// `alreadyCompressed` guarda los datos sin volver a pasarlos por deflate:
    /// es el caso de los PNG de las capas, que ya vienen comprimidos.
    bool add(const QString &name, const QByteArray &data, bool alreadyCompressed = false);
    /// Escribe el directorio central y cierra. Sin esto el ZIP no es válido.
    bool finish();

    QString lastError() const { return m_lastError; }

private:
    enum class Mode { Closed, Reading, Writing };
    /// Traduce el último error de miniz a texto para el aviso al usuario.
    void setErrorFromZip();

    mz_zip_archive m_zip;
    Mode m_mode = Mode::Closed;
    QString m_lastError;
};

} // namespace nsp
