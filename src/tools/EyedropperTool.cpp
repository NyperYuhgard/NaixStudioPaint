#include "tools/EyedropperTool.h"

#include "canvas/CanvasWidget.h"
#include "core/Document.h"
#include "core/Layer.h"
#include "tools/ToolManager.h"

#include <QImage>

namespace nsp {

void EyedropperTool::beginStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    Document *doc = canvas->document();
    if (!doc)
        return;

    // Alt muestrea solo la capa activa; si no hay capa válida se cae al
    // compuesto, igual que sin Alt.
    QImage sample;
    if (event.modifiers.testFlag(Qt::AltModifier) && doc->activeLayer())
        sample = doc->activeLayer()->image();
    else
        sample = doc->compositeImage();

    const int w = sample.width();
    const int h = sample.height();
    const int cx = qBound(0, int(event.pos.x()), w - 1);
    const int cy = qBound(0, int(event.pos.y()), h - 1);

    // Promedio 3x3 (recortado a los bordes).
    int r = 0, g = 0, b = 0, a = 0, n = 0;
    for (int y = qMax(0, cy - 1); y <= qMin(h - 1, cy + 1); ++y) {
        for (int x = qMax(0, cx - 1); x <= qMin(w - 1, cx + 1); ++x) {
            const QRgb px = sample.pixel(x, y);
            r += qRed(px);
            g += qGreen(px);
            b += qBlue(px);
            a += qAlpha(px);
            ++n;
        }
    }
    if (n == 0)
        return;

    const QColor color(qRound(r / double(n)), qRound(g / double(n)),
                       qRound(b / double(n)), qRound(a / double(n)));
    canvas->toolManager()->setBrushColor(color);
    canvas->update();
}

} // namespace nsp
