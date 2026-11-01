#include "io/ZipArchive.h"

namespace nsp {

namespace {

/// Nivel para lo que ya viene comprimido por dentro (un PNG): volver a pasar
/// el deflate solo cuesta tiempo y no ahorra casi bytes.
constexpr mz_uint kStore = MZ_NO_COMPRESSION;
constexpr mz_uint kDeflate = MZ_DEFAULT_COMPRESSION;
/// Con muchos archivos, miniz ordena el directorio central en cada alta; sin
/// ese orden no se pierde nada y el guardado deja de ser cuadrático.
constexpr mz_uint kFlags = MZ_ZIP_FLAG_DO_NOT_SORT_CENTRAL_DIRECTORY;

} // namespace

ZipArchive::~ZipArchive()
{
    if (m_mode != Mode::Closed)
        mz_zip_end(&m_zip);
}

bool ZipArchive::looksLikeZip(const QByteArray &head)
{
    return head.size() >= 2 && head[0] == 'P' && head[1] == 'K';
}

void ZipArchive::setErrorFromZip()
{
    const mz_zip_error err = mz_zip_get_last_error(&m_zip);
    m_lastError = QString::fromUtf8(mz_zip_get_error_string(err));
}

bool ZipArchive::openForRead(const QString &path)
{
    if (m_mode != Mode::Closed)
        return false;
    memset(&m_zip, 0, sizeof(m_zip));
    if (!mz_zip_reader_init_file(&m_zip, path.toUtf8().constData(), 0)) {
        setErrorFromZip();
        return false;
    }
    m_mode = Mode::Reading;
    return true;
}

bool ZipArchive::has(const QString &name)
{
    if (m_mode != Mode::Reading)
        return false;
    return mz_zip_reader_locate_file(&m_zip, name.toUtf8().constData(), nullptr, 0) >= 0;
}

QByteArray ZipArchive::read(const QString &name)
{
    if (m_mode != Mode::Reading)
        return QByteArray();

    size_t size = 0;
    void *data = mz_zip_reader_extract_file_to_heap(
        &m_zip, name.toUtf8().constData(), &size, 0);
    if (!data) {
        setErrorFromZip();
        return QByteArray();
    }
    const QByteArray bytes(static_cast<const char *>(data), int(size));
    mz_free(data);
    return bytes;
}

bool ZipArchive::openForWrite(const QString &path)
{
    if (m_mode != Mode::Closed)
        return false;
    memset(&m_zip, 0, sizeof(m_zip));
    if (!mz_zip_writer_init_file(&m_zip, path.toUtf8().constData(), 0)) {
        setErrorFromZip();
        return false;
    }
    m_mode = Mode::Writing;
    return true;
}

bool ZipArchive::add(const QString &name, const QByteArray &data, bool alreadyCompressed)
{
    if (m_mode != Mode::Writing)
        return false;
    const mz_uint level = alreadyCompressed ? kStore : kDeflate;
    if (!mz_zip_writer_add_mem(&m_zip, name.toUtf8().constData(), data.constData(),
                               size_t(data.size()), level | kFlags)) {
        setErrorFromZip();
        return false;
    }
    return true;
}

bool ZipArchive::finish()
{
    if (m_mode != Mode::Writing)
        return false;
    if (!mz_zip_writer_finalize_archive(&m_zip)) {
        setErrorFromZip();
        mz_zip_writer_end(&m_zip);
        m_mode = Mode::Closed;
        return false;
    }
    mz_zip_writer_end(&m_zip);
    m_mode = Mode::Closed;
    return true;
}

} // namespace nsp
