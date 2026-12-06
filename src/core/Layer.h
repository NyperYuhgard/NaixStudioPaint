#pragma once

#include <QColor>
#include <QImage>
#include <QString>
#include <QPoint>

namespace nsp {

enum class BlendMode {
    Normal,
    Multiply,
    Screen,
    Add,
    Subtract,
    Overlay
};

/// Una capa de píxeles, o una carpeta que agrupa a las que vienen justo
/// después de ella en el mazo del documento.
///
/// La carpeta no tiene imagen: es la forma aplanada del árbol, igual que la
/// guarda Krita. `parentId` dice en qué carpeta está y `id` es un número
/// estable que sobrevive a mover la capa de sitio, así que la interfaz puede
/// reconocer la fila aunque cambie de índice.
class Layer {
public:
    Layer() = default;
    Layer(int width, int height, const QString &name = QStringLiteral("Capa 1"));

    /// Fabrica una carpeta vacía.
    static Layer folder(const QString &name);

    const QString &name() const { return m_name; }
    void setName(const QString &name) { m_name = name; }

    /// Pedir la imagen para escribir es lo que caduca la miniatura de la lista
    /// de capas. Se cuenta aquí y no fiándose del puntero del buffer: un
    /// relleno o un pintado con QPainter sobre la misma imagen deja el mismo
    /// puntero y la lista se quedaría con la miniatura vieja. Quien solo lee
    /// pisa la variante constante y no paga nada; el que pide la imagen para
    /// otra cosa y no escribe, sobra una miniatura más, y se rehace perezosa.
    QImage &image() { touch(); return m_image; }
    const QImage &image() const { return m_image; }

    /// La revisión de lo pintado: la lista de capas la guarda con su miniatura
    /// para saber si le toca rehacerla. Copiar una capa se la lleva con su
    /// contenido, así que dos capas hermanas comparten revisión y buffer.
    qint64 revision() const { return m_revision; }
    void touch() { ++m_revision; }

    qint64 id() const { return m_id; }
    void setId(qint64 id) { m_id = id; }
    /// 0 = suelta en la raíz del documento.
    qint64 parentId() const { return m_parentId; }
    void setParentId(qint64 parentId) { m_parentId = parentId; }

    bool isFolder() const { return m_isFolder; }
    void setIsFolder(bool folder) { m_isFolder = folder; }

    /// Color de la etiqueta de la lista de capas; inválido si no lleva ninguna.
    QColor tag() const { return m_tag; }
    void setTag(const QColor &tag) { m_tag = tag; }

    /// Pass-through: la carpeta se comporta como si no existiera a la hora de
    /// componer, que es como viene Krita con los grupos nuevos.
    bool passThrough() const { return m_opacity == 1.0 && m_blendMode == BlendMode::Normal; }

    bool visible() const { return m_visible; }
    void setVisible(bool visible) { m_visible = visible; }

    qreal opacity() const { return m_opacity; }
    void setOpacity(qreal opacity) { m_opacity = qBound(0.0, opacity, 1.0); }

    BlendMode blendMode() const { return m_blendMode; }
    void setBlendMode(BlendMode mode) { m_blendMode = mode; }

    bool locked() const { return m_locked; }
    void setLocked(bool locked) { m_locked = locked; }

    /// Bloqueo de alfa: conserva la transparencia de la capa al pintar.
    bool alphaLocked() const { return m_alphaLocked; }
    void setAlphaLocked(bool locked) { m_alphaLocked = locked; }

    /// Recorte a la capa de abajo: solo se ve donde la capa inmediatamente
    /// inferior tiene alfa.
    bool clipped() const { return m_clipped; }
    void setClipped(bool clipped) { m_clipped = clipped; }

    QPoint offset() const { return m_offset; }
    void setOffset(const QPoint &offset) { m_offset = offset; }

    void clear();

private:
    QString m_name;
    QImage m_image;
    qint64 m_id = 0;
    qint64 m_parentId = 0;
    bool m_isFolder = false;
    QColor m_tag;
    bool m_visible = true;
    qreal m_opacity = 1.0;
    BlendMode m_blendMode = BlendMode::Normal;
    bool m_locked = false;
    bool m_alphaLocked = false;
    bool m_clipped = false;
    QPoint m_offset;
    qint64 m_revision = 0;
};

} // namespace nsp
