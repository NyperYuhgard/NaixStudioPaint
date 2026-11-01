#include "core/Layer.h"

namespace nsp {

Layer::Layer(int width, int height, const QString &name)
    : m_name(name)
    , m_image(width, height, QImage::Format_ARGB32_Premultiplied)
{
    m_image.fill(Qt::transparent);
}

Layer Layer::folder(const QString &name)
{
    Layer layer;
    layer.m_name = name;
    layer.m_isFolder = true;
    return layer;
}

void Layer::clear()
{
    m_image.fill(Qt::transparent);
    // Se vacía el buffer sin pasar por image(), así que la revisión se mueve a
    // mano: si no, la lista de capas seguiría mostrando lo que había antes.
    touch();
}

} // namespace nsp
