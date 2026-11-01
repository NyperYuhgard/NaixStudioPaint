#include "tools/MagicWandTool.h"

#include "canvas/CanvasWidget.h"
#include "core/Document.h"
#include "core/Layer.h"
#include "tools/ToolManager.h"

#include <QImage>
#include <QRegion>
#include <QStack>
#include <QVector>
#include <cstring>

namespace nsp {

namespace {

inline bool colorClose(QRgb a, QRgb b, int tol)
{
    const int dr = qRed(a) - qRed(b);
    const int dg = qGreen(a) - qGreen(b);
    const int db = qBlue(a) - qBlue(b);
    return (dr >= -tol && dr <= tol) && (dg >= -tol && dg <= tol)
        && (db >= -tol && db <= tol);
}

/// Flood fill contiguo con span-fill clásico. Usa un buffer uint8_t en vez
/// de QBitArray para evitar overhead de manipulación de bits.
QRegion floodFillContiguous(const QImage &img, int seedX, int seedY, QRgb seed, int tol)
{
    const int w = img.width();
    const int h = img.height();
    const int stride = w;
    const uchar *bits = img.constBits();
    const int bpl = img.bytesPerLine();

    auto px = [bits, bpl](int x, int y) -> QRgb {
        return *reinterpret_cast<const QRgb *>(bits + y * bpl + x * 4);
    };

    // Buffer de visitados: 1 byte por píxel (más rápido que QBitArray).
    QVector<quint8> seen(size_t(w) * size_t(h), 0);
    quint8 *sv = seen.data();
    auto isSeen = [sv, stride](int x, int y) { return sv[y * stride + x]; };
    auto markSeen = [sv, stride](int x, int y) { sv[y * stride + x] = 1; };

    if (!colorClose(px(seedX, seedY), seed, tol))
        return QRegion();

    QVector<QRect> spans;
    spans.reserve(256);

    QStack<QPoint> stack;
    stack.reserve(256);
    stack.push(QPoint(seedX, seedY));

    while (!stack.isEmpty()) {
        const QPoint pt = stack.pop();
        const int sx = pt.x();
        const int sy = pt.y();
        if (sx < 0 || sy < 0 || sx >= w || sy >= h)
            continue;
        if (isSeen(sx, sy))
            continue;
        if (!colorClose(px(sx, sy), seed, tol))
            continue;

        // Expandir tramo horizontal.
        int x0 = sx;
        while (x0 > 0 && !isSeen(x0 - 1, sy) && colorClose(px(x0 - 1, sy), seed, tol))
            --x0;
        int x1 = sx;
        while (x1 + 1 < w && !isSeen(x1 + 1, sy) && colorClose(px(x1 + 1, sy), seed, tol))
            ++x1;

        for (int x = x0; x <= x1; ++x)
            markSeen(x, sy);
        spans.append(QRect(x0, sy, x1 - x0 + 1, 1));

        // Escanear filas adyacentes: solo empujar inicios de segmentos nuevos.
        auto scanAdjRow = [&](int yAdj) {
            if (yAdj < 0 || yAdj >= h)
                return;
            const QRgb *row = reinterpret_cast<const QRgb *>(bits + yAdj * bpl);
            int x = x0;
            while (x <= x1) {
                // Saltar píxeles ya vistos o que no coinciden.
                while (x <= x1 && (sv[yAdj * stride + x] || !colorClose(row[x], seed, tol)))
                    ++x;
                if (x > x1)
                    break;
                // Fin del segmento.
                int segEnd = x;
                while (segEnd + 1 <= x1 && !sv[yAdj * stride + segEnd + 1]
                       && colorClose(row[segEnd + 1], seed, tol))
                    ++segEnd;
                stack.push(QPoint(x, yAdj));
                x = segEnd + 2;
            }
        };

        scanAdjRow(sy - 1);
        scanAdjRow(sy + 1);
    }

    QRegion region;
    if (!spans.isEmpty())
        region.setRects(spans.constData(), spans.size());
    return region;
}

QRegion selectAllSimilar(const QImage &img, QRgb seed, int tol)
{
    const int w = img.width();
    const int h = img.height();
    const uchar *bits = img.constBits();
    const int bpl = img.bytesPerLine();

    QVector<QRect> spans;
    spans.reserve(256);

    for (int y = 0; y < h; ++y) {
        const auto *row = reinterpret_cast<const QRgb *>(bits + y * bpl);
        int x0 = -1;
        for (int x = 0; x < w; ++x) {
            if (colorClose(row[x], seed, tol)) {
                if (x0 < 0)
                    x0 = x;
            } else {
                if (x0 >= 0) {
                    spans.append(QRect(x0, y, x - x0, 1));
                    x0 = -1;
                }
            }
        }
        if (x0 >= 0)
            spans.append(QRect(x0, y, w - x0, 1));
    }

    QRegion region;
    if (!spans.isEmpty())
        region.setRects(spans.constData(), spans.size());
    return region;
}

QRegion selectEmptySpace(const QImage &img, int tol)
{
    const int w = img.width();
    const int h = img.height();
    const uchar *bits = img.constBits();
    const int bpl = img.bytesPerLine();

    QVector<QRect> spans;
    spans.reserve(256);

    for (int y = 0; y < h; ++y) {
        const auto *row = reinterpret_cast<const QRgb *>(bits + y * bpl);
        int x0 = -1;
        for (int x = 0; x < w; ++x) {
            if (qAlpha(row[x]) <= tol) {
                if (x0 < 0)
                    x0 = x;
            } else {
                if (x0 >= 0) {
                    spans.append(QRect(x0, y, x - x0, 1));
                    x0 = -1;
                }
            }
        }
        if (x0 >= 0)
            spans.append(QRect(x0, y, w - x0, 1));
    }

    QRegion region;
    if (!spans.isEmpty())
        region.setRects(spans.constData(), spans.size());
    return region;
}

} // namespace

void MagicWandTool::beginStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    Document *doc = canvas->document();
    if (!doc)
        return;

    QImage img;
    if (m_sample == WandSample::ActiveLayer && doc->activeLayer())
        img = doc->activeLayer()->image().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    else
        img = doc->compositeImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);

    const int w = img.width();
    const int h = img.height();
    const int x = qBound(0, int(event.pos.x()), w - 1);
    const int y = qBound(0, int(event.pos.y()), h - 1);

    const QRgb seed = img.constBits()
        ? *reinterpret_cast<const QRgb *>(
              img.constBits() + y * img.bytesPerLine() + x * 4)
        : QRgb(0);

    QRegion region;
    switch (m_mode) {
    case WandMode::EmptySpace:
        region = selectEmptySpace(img, m_tolerance);
        break;
    case WandMode::AllSimilar:
        region = selectAllSimilar(img, seed, m_tolerance);
        break;
    case WandMode::Contiguous:
        region = floodFillContiguous(img, x, y, seed, m_tolerance);
        break;
    }

    if (event.modifiers.testFlag(Qt::ShiftModifier))
        doc->setSelection(doc->selection() + region);
    else if (event.modifiers.testFlag(Qt::AltModifier))
        doc->setSelection(doc->selection() - region);
    else
        doc->setSelection(region);

    doc->setSelectionQuad(QPolygonF());
    canvas->update();
}

void MagicWandTool::continueStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    Q_UNUSED(canvas)
    Q_UNUSED(event)
}

void MagicWandTool::endStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    Q_UNUSED(canvas)
    Q_UNUSED(event)
}

} // namespace nsp
