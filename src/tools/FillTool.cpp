#include "tools/FillTool.h"

#include "canvas/CanvasWidget.h"
#include "core/Document.h"
#include "core/Layer.h"
#include "tools/ToolManager.h"

#include <QImage>
#include <QPainter>
#include <QStack>
#include <QVector>

namespace nsp {

namespace {

inline bool colorClose(const QRgb &a, const QRgb &b, int tol255)
{
    const int dr = qAbs(qRed(a) - qRed(b));
    const int dg = qAbs(qGreen(a) - qGreen(b));
    const int db = qAbs(qBlue(a) - qBlue(b));
    const int da = qAbs(qAlpha(a) - qAlpha(b));
    return dr <= tol255 && dg <= tol255 && db <= tol255 && da <= tol255;
}

} // namespace

void FillTool::beginStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    Document *doc = canvas->document();
    if (!doc)
        return;

    Layer *layer = doc->activeLayer();
    if (!layer || layer->locked())
        return;

    QImage img = layer->image().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int w = img.width();
    const int h = img.height();
    const QPointF bufferPos = event.pos;
    const int x = qBound(0, int(bufferPos.x()), w - 1);
    const int y = qBound(0, int(bufferPos.y()), h - 1);

    const QRgb seed = img.pixel(x, y);
    const QColor fillColor = canvas->toolManager()->brushSettings().color();
    const QRgb target = qRgba(fillColor.red(), fillColor.green(), fillColor.blue(), fillColor.alpha());

    if (colorClose(seed, target, 0))
        return;

    // El relleno va a cambiar algo: recién ahora tiene sentido el snapshot.
    doc->pushUndo();

    const int tol = qRound(m_tolerance * 255.0);
    // Sin buffer de visitados, un píxel ya rellenado puede seguir
    // coincidiendo con la semilla (tolerancia > 0) y el relleno no para.
    QVector<quint8> seen(size_t(w) * size_t(h), 0);
    QStack<QPoint> stack;
    seen[size_t(y) * w + x] = 1;
    stack.push(QPoint(x, y));

    auto tryPush = [&](int nx, int ny) {
        if (nx < 0 || nx >= w || ny < 0 || ny >= h)
            return;
        quint8 &s = seen[size_t(ny) * w + nx];
        if (s)
            return;
        s = 1;
        if (colorClose(img.pixel(nx, ny), seed, tol))
            stack.push(QPoint(nx, ny));
    };

    const bool alphaLocked = layer->alphaLocked();
    while (!stack.isEmpty()) {
        const QPoint p = stack.pop();
        if (alphaLocked) {
            // Con alfa bloqueado solo cambia el color; la transparencia se queda.
            const int a = qAlpha(img.pixel(p.x(), p.y()));
            img.setPixel(p.x(), p.y(),
                         qRgba(fillColor.red() * a / 255, fillColor.green() * a / 255,
                               fillColor.blue() * a / 255, a));
        } else {
            img.setPixel(p.x(), p.y(), target);
        }
        tryPush(p.x() + 1, p.y());
        tryPush(p.x() - 1, p.y());
        tryPush(p.x(), p.y() + 1);
        tryPush(p.x(), p.y() - 1);
    }

    layer->image() = img;
    canvas->update();
}

} // namespace nsp
