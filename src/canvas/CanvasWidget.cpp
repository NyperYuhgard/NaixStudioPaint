#include "canvas/CanvasWidget.h"

#include "core/Document.h"
#include "tools/Tool.h"
#include "tools/ToolManager.h"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFileInfo>
#include <QMimeData>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLWidget>
#include <QPaintEngine>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <QTabletEvent>
#include <QTransform>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>

#include "ui/PreferencesDialog.h"

namespace nsp {

/// Vista OpenGL para el lienzo. Pinta delegando en CanvasWidget::paintCanvas().
class GLCanvasView : public QOpenGLWidget {
public:
    explicit GLCanvasView(CanvasWidget *owner) : QOpenGLWidget(owner), m_owner(owner) {}
protected:
    void paintEvent(QPaintEvent *event) override {
        Q_UNUSED(event);
        if (m_owner)
            m_owner->paintCanvas(this);
    }
private:
    CanvasWidget *m_owner = nullptr;
};

CanvasWidget::CanvasWidget(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_OpaquePaintEvent, false);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(320, 240);
    setContextMenuPolicy(Qt::DefaultContextMenu);
    setAcceptDrops(true);

    const bool gpu = PreferencesDialog::renderBackend() == QStringLiteral("gpu");
    if (gpu) {
        // Lienzo real como QOpenGLWidget. Se usa OpenGL básico de Qt (QPainter
        // sobre OpenGL) sin shaders/características avanzadas.
        auto *gl = new GLCanvasView(this);
        gl->setObjectName(QStringLiteral("naixCanvasView"));
        gl->setMouseTracking(true);
        gl->setFocusPolicy(Qt::StrongFocus);
        gl->setAcceptDrops(true);
        gl->setAutoFillBackground(false);
        gl->setContextMenuPolicy(Qt::DefaultContextMenu);
        gl->setUpdateBehavior(QOpenGLWidget::NoPartialUpdate);

        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        layout->addWidget(gl);

        m_view = gl;
        m_view->installEventFilter(this);
    } else {
        // CPU: raster QWidget (camino original, rápido/compatible).
        m_view = this;
    }
}

static QSize canvasViewSize(QWidget *container, QWidget *view)
{
    if (view && view != container)
        return view->size();
    return container->size();
}

bool CanvasWidget::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_view && m_view != this) {
        switch (event->type()) {
        case QEvent::Resize:
            resizeEvent(static_cast<QResizeEvent *>(event));
            break;
        case QEvent::MouseButtonPress:
            mousePressEvent(static_cast<QMouseEvent *>(event));
            return true;
        case QEvent::MouseMove:
            mouseMoveEvent(static_cast<QMouseEvent *>(event));
            return true;
        case QEvent::MouseButtonRelease:
            mouseReleaseEvent(static_cast<QMouseEvent *>(event));
            return true;
        case QEvent::TabletPress:
        case QEvent::TabletMove:
        case QEvent::TabletRelease:
            tabletEvent(static_cast<QTabletEvent *>(event));
            return true;
        case QEvent::Wheel:
            wheelEvent(static_cast<QWheelEvent *>(event));
            return true;
        case QEvent::KeyPress:
            keyPressEvent(static_cast<QKeyEvent *>(event));
            return false;
        case QEvent::KeyRelease:
            keyReleaseEvent(static_cast<QKeyEvent *>(event));
            return false;
        case QEvent::DragEnter:
            dragEnterEvent(static_cast<QDragEnterEvent *>(event));
            return true;
        case QEvent::Drop:
            dropEvent(static_cast<QDropEvent *>(event));
            return true;
        default:
            break;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void CanvasWidget::setDocument(Document *document)
{
    m_document = document;
    m_compositeDirty = true;
    m_onionDirty = true;
    zoomToFit();
    if (m_view) m_view->update();
    else update();
}

void CanvasWidget::notifyDocumentChanged()
{
    m_compositeDirty = true;
    if (m_view) m_view->update();
    else update();
    emit contentChanged();
}

void CanvasWidget::setToolManager(ToolManager *manager)
{
    m_toolManager = manager;
}

void CanvasWidget::setStabilizerStrength(int strength)
{
    m_smoother.setStrength(strength);
}

QPointF CanvasWidget::widgetToDocument(const QPointF &pos) const
{
    const QSize vs = canvasViewSize(const_cast<CanvasWidget*>(this), m_view);
    const QPointF viewCenter = QPointF(vs.width() / 2.0, vs.height() / 2.0);
    const QPointF viewPos = pos - viewCenter;
    return m_center + QPointF(viewPos.x() / m_zoom, viewPos.y() / m_zoom);
}

QPointF CanvasWidget::documentToWidget(const QPointF &pos) const
{
    const QSize vs = canvasViewSize(const_cast<CanvasWidget*>(this), m_view);
    const QPointF viewCenter = QPointF(vs.width() / 2.0, vs.height() / 2.0);
    const QPointF docRel = pos - m_center;
    return viewCenter + QPointF(docRel.x() * m_zoom, docRel.y() * m_zoom);
}

QRectF CanvasWidget::documentVisibleRect() const
{
    if (!m_document)
        return QRectF();
    const QRectF cr = m_document->canvasRect();
    return QRectF(documentToWidget(cr.topLeft()),
                  documentToWidget(cr.bottomRight()))
        .normalized();
}

void CanvasWidget::zoomIn()
{
    setZoom(m_zoom * 1.25);
}

void CanvasWidget::zoomOut()
{
    setZoom(m_zoom / 1.25);
}

void CanvasWidget::zoomActualSize()
{
    setZoom(1.0);
}

void CanvasWidget::zoomToFit()
{
    if (!m_document)
        return;
    const QRectF cr = m_document->canvasRect();
    const QSize vs = canvasViewSize(this, m_view);
    const qreal fx = qMax<qreal>(0.01, qreal(vs.width() - 40) / cr.width());
    const qreal fy = qMax<qreal>(0.01, qreal(vs.height() - 40) / cr.height());
    setZoom(qMin(fx, fy));
    m_center = cr.center();
    emit viewChanged();
    if (m_view) m_view->update(); else update();
}

void CanvasWidget::setZoom(qreal zoom)
{
    m_zoom = qBound<qreal>(0.02, zoom, 64.0);
    emit zoomChanged(m_zoom);
    emit viewChanged();
    if (m_view) m_view->update(); else update();
}

QSize CanvasWidget::minimumSizeHint() const
{
    return QSize(320, 240);
}

void CanvasWidget::panBy(const QPointF &widgetDelta)
{
    m_center -= QPointF(widgetDelta.x() / m_zoom, widgetDelta.y() / m_zoom);
    emit viewChanged();
    if (m_view) m_view->update(); else update();
}

QPointF CanvasWidget::applySnap(const QPointF &worldPos) const
{
    if (!m_perspective.enabled() || !m_document)
        return worldPos;
    return m_perspective.project(worldPos, m_snapTolerance / m_zoom);
}

qreal CanvasWidget::magnetAxisX(qreal raw)
{
    if (!m_document)
        return raw;
    const qreal centerX = m_document->width() / 2.0;
    const qreal entry = 8.0 / m_zoom;      // zona de captura (px widget)
    const qreal exit = entry * 4.0;        // zona de salida (histéresis)
    if (m_magnetX) {
        if (qAbs(raw - centerX) > exit) {
            m_magnetX = false;
            return raw;
        }
        return centerX;
    }
    if (qAbs(raw - centerX) <= entry) {
        m_magnetX = true;
        return centerX;
    }
    return raw;
}

qreal CanvasWidget::magnetAxisY(qreal raw)
{
    if (!m_document)
        return raw;
    const qreal centerY = m_document->height() / 2.0;
    const qreal entry = 8.0 / m_zoom;
    const qreal exit = entry * 4.0;
    if (m_magnetY) {
        if (qAbs(raw - centerY) > exit) {
            m_magnetY = false;
            return raw;
        }
        return centerY;
    }
    if (qAbs(raw - centerY) <= entry) {
        m_magnetY = true;
        return centerY;
    }
    return raw;
}

CanvasWidget::DragTarget CanvasWidget::hitTestGuides(const QPointF &widgetPos, int *index) const
{
    if (index)
        *index = -1;

    const QPointF world = widgetToDocument(widgetPos);
    const qreal grab = 12.0 / m_zoom; // tolerancia de agarre en px de mundo

    // 1) Centro de simetría.
    if (m_symmetry.enabled()) {
        if (QLineF(world, m_symmetry.center).length() <= grab)
            return DragTarget::SymmetryCenter;
        if (m_symmetry.mirrorH && qAbs(world.x() - m_symmetry.center.x()) <= grab)
            return DragTarget::SymmetryAxisH;
        if (m_symmetry.mirrorV && qAbs(world.y() - m_symmetry.center.y()) <= grab)
            return DragTarget::SymmetryAxisV;
    }

    // 2) Guías de perspectiva: horizonte y puntos de fuga.
    if (m_perspective.enabled()) {
        const QVector<QPointF> &vps = m_perspective.vanishingPoints();
        for (int i = 0; i < vps.size(); ++i) {
            if (QLineF(world, vps[i]).length() <= grab) {
                if (index)
                    *index = i;
                return DragTarget::PerspectiveVP;
            }
        }
        if (qAbs(world.y() - m_perspective.horizonY()) <= grab)
            return DragTarget::PerspectiveHorizon;
    }
    return DragTarget::None;
}

void CanvasWidget::handlePress(const QPointF &widgetPos, qreal pressure, Qt::MouseButton button,
                               Qt::KeyboardModifiers modifiers)
{
    if (!m_document || !m_toolManager)
        return;

    // Pan con espaciador, botón central o herramienta Mano.
    if (m_spaceHeld || button == Qt::MiddleButton
        || (m_toolManager && m_toolManager->currentToolId() == ToolManager::ToolId::Hand)) {
        m_dragTarget = DragTarget::Pan;
        m_lastPanPos = widgetPos;
        setCursor(Qt::ClosedHandCursor);
        return;
    }

    // Zoom con arrastre: herramienta Zoom, o Ctrl+Espacio en cualquier
    // herramienta. Arriba/derecha acerca, abajo/izquierda aleja.
    if (button == Qt::LeftButton
        && ((m_toolManager && m_toolManager->currentToolId() == ToolManager::ToolId::Zoom)
            || m_ctrlSpaceHeld)) {
        m_dragTarget = DragTarget::DragZoom;
        m_dragStartDoc = widgetToDocument(widgetPos);
        m_lastPanPos = widgetPos;
        setCursor(Qt::SizeVerCursor);
        return;
    }

    if (button == Qt::LeftButton) {
        // Arrastre de guías de asistencia tiene prioridad sobre el trazo.
        const DragTarget target = hitTestGuides(widgetPos, &m_dragIndex);
        if (target != DragTarget::None) {
            m_dragTarget = target;
            m_dragStartDoc = widgetToDocument(widgetPos);
            m_dragLastWidget = widgetPos;
            m_magnetX = false;
            m_magnetY = false;
            setCursor(Qt::SizeAllCursor);
            return;
        }
    }

    if (button != Qt::LeftButton)
        return;

    const QPointF worldPos = widgetToDocument(widgetPos);

    Tool *tool = m_toolManager->currentTool();
    Layer *layer = m_document->activeLayer();
    const bool needsLayer = tool ? tool->requiresUnlockedLayer() : true;
    if (needsLayer && (!layer || layer->locked()))
        return;

    m_smoother.reset(worldPos, pressure);
    const QPointF snapped = applySnap(worldPos);

    // Convertir a coordenadas de capa (restar offset de la capa activa).
    const QPoint layerOff = layer ? layer->offset() : QPoint();
    const QPointF layerSnapped = snapped - layerOff;

    ToolEvent ev;
    ev.pos = layerSnapped;
    ev.lastPos = layerSnapped;
    ev.pressure = pressure;
    ev.leftPressed = true;
    ev.firstPress = true;
    ev.modifiers = modifiers;
    m_toolManager->beginStroke(this, ev);
    m_compositeDirty = true;

    m_strokeActive = true;
    m_lastDocPos = layerSnapped;
    m_lastPressure = pressure;
}

void CanvasWidget::handleMove(const QPointF &widgetPos, qreal pressure, Qt::MouseButtons buttons,
                              Qt::KeyboardModifiers modifiers)
{
    if (m_dragTarget == DragTarget::Pan) {
        panBy(widgetPos - m_lastPanPos);
        m_lastPanPos = widgetPos;
        return;
    }

    if (m_dragTarget == DragTarget::DragZoom) {
        const qreal dy = widgetPos.y() - m_lastPanPos.y();
        const qreal factor = qPow(1.02, -dy);
        const qreal newZoom = qBound<qreal>(0.02, m_zoom * factor, 64.0);
        // Anclar el zoom al punto del documento bajo el cursor.
        const QPointF anchorDoc = widgetToDocument(widgetPos);
        m_center = anchorDoc - (anchorDoc - m_center) * (m_zoom / newZoom);
        m_zoom = newZoom;
        emit zoomChanged(m_zoom);
        emit viewChanged();
        m_lastPanPos = widgetPos;
        if (m_view) m_view->update(); else update();
        return;
    }

    if (m_dragTarget == DragTarget::SymmetryCenter) {
        const QPointF doc = widgetToDocument(widgetPos);
        m_symmetry.center.setX(magnetAxisX(doc.x()));
        m_symmetry.center.setY(magnetAxisY(doc.y()));
        if (m_view) m_view->update(); else update();
        return;
    }
    if (m_dragTarget == DragTarget::SymmetryAxisH) {
        m_symmetry.center.setX(magnetAxisX(widgetToDocument(widgetPos).x()));
        if (m_view) m_view->update(); else update();
        return;
    }
    if (m_dragTarget == DragTarget::SymmetryAxisV) {
        m_symmetry.center.setY(magnetAxisY(widgetToDocument(widgetPos).y()));
        if (m_view) m_view->update(); else update();
        return;
    }
    if (m_dragTarget == DragTarget::PerspectiveHorizon) {
        m_perspective.setHorizonY(widgetToDocument(widgetPos).y());
        if (m_view) m_view->update(); else update();
        return;
    }
    if (m_dragTarget == DragTarget::PerspectiveVP) {
        if (m_dragIndex >= 0 && m_dragIndex < m_perspective.vanishingPoints().size())
            m_perspective.vanishingPoints()[m_dragIndex] = widgetToDocument(widgetPos);
        if (m_view) m_view->update(); else update();
        return;
    }

    if (!m_strokeActive || !m_toolManager || !m_document)
        return;

    const QPointF worldPos = widgetToDocument(widgetPos);

    const QPointF smoothed = m_smoother.push(worldPos);
    const QPointF snapped = applySnap(smoothed);

    Layer *layer = m_document ? m_document->activeLayer() : nullptr;
    const QPoint layerOff = layer ? layer->offset() : QPoint();
    const QPointF layerSnapped = snapped - layerOff;

    ToolEvent ev;
    ev.pos = layerSnapped;
    ev.lastPos = m_lastDocPos;
    ev.pressure = pressure;
    ev.leftPressed = buttons.testFlag(Qt::LeftButton);
    ev.modifiers = modifiers;
    m_toolManager->continueStroke(this, ev);
    m_compositeDirty = true;

    m_lastDocPos = layerSnapped;
    m_lastPressure = pressure;
}

void CanvasWidget::handleRelease(const QPointF &widgetPos, Qt::MouseButton button,
                                 Qt::KeyboardModifiers modifiers)
{
    if (m_dragTarget != DragTarget::None) {
        m_dragTarget = DragTarget::None;
        m_dragIndex = -1;
        m_magnetX = false;
        m_magnetY = false;
        setCursor(m_spaceHeld ? Qt::OpenHandCursor
                              : m_toolManager ? m_toolManager->currentCursor() : Qt::CrossCursor);
        return;
    }

    if (!m_strokeActive || button != Qt::LeftButton)
        return;

    const QPointF worldPos = widgetToDocument(widgetPos);

    Layer *layer = m_document ? m_document->activeLayer() : nullptr;
    const QPoint layerOff = layer ? layer->offset() : QPoint();
    const QPointF layerPos = worldPos - layerOff;

    ToolEvent ev;
    ev.pos = layerPos;
    ev.lastPos = m_lastDocPos;
    ev.pressure = m_lastPressure;
    ev.leftPressed = false;
    ev.modifiers = modifiers;
    m_toolManager->endStroke(this, ev);

    m_strokeActive = false;
    m_lastDocPos = layerPos;
    notifyDocumentChanged();
}

namespace {

/// Calca de un fotograma vecino: el tinte entra solo donde había dibujo
/// (`SourceAtop` respeta el alfa de destino), así que la calca sale coloreada
/// pero conserva sus luces y sus sombras en vez de quedarse en una silueta.
void calca(const QImage &origen, const QColor &tinte, qreal fuerza, QImage &acumulador)
{
    QImage paso = origen.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QPainter p(&paso);
    p.setCompositionMode(QPainter::CompositionMode_SourceAtop);
    p.setOpacity(0.65);
    p.fillRect(paso.rect(), tinte);
    p.end();

    QPainter q(&acumulador);
    q.setOpacity(fuerza);
    q.drawImage(0, 0, paso);
    q.end();
}

} // namespace

void CanvasWidget::setOnionRadius(int radius)
{
    radius = qBound(0, radius, 3);
    if (radius == m_onionRadius)
        return;
    m_onionRadius = radius;
    m_onionDirty = true;
    if (m_view) m_view->update(); else update();
}

void CanvasWidget::rebuildOnion()
{
    m_onionDirty = false;
    m_onionPrev = QImage();
    m_onionNext = QImage();
    // El fotograma del que se parte queda anotado aunque no salga ninguna calca:
    // si no, paintEvent creería que cambió y volvería aquí en cada cuadro.
    m_onionFrame = m_document ? m_document->currentFrameIndex() : -1;
    if (!m_document || m_onionRadius <= 0 || m_document->frameCount() < 2)
        return;

    const int n = m_document->frameCount();
    const QSize t(m_document->width(), m_document->height());
    m_onionPrev = QImage(t, QImage::Format_ARGB32_Premultiplied);
    m_onionPrev.fill(Qt::transparent);
    m_onionNext = m_onionPrev.copy();

    // Como en Krita: lo de antes azulado y lo de después enrojecido, cada
    // escalón más flojo que el anterior.
    for (int k = 1; k <= m_onionRadius; ++k) {
        const qreal fuerza = 0.45 / k;
        if (m_onionFrame - k >= 0)
            calca(m_document->compositeFrame(m_onionFrame - k),
                  QColor(64, 124, 232), fuerza, m_onionPrev);
        if (m_onionFrame + k < n)
            calca(m_document->compositeFrame(m_onionFrame + k),
                  QColor(232, 84, 64), fuerza, m_onionNext);
    }
}

void CanvasWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)
    paintCanvas(this);
}

void CanvasWidget::paintCanvas(QWidget *target)
{
    QPainter p(target);

    // Información útil para depuración: confirma si el paint está corriendo sobre
    // OpenGL (GPU) o sobre el raster por software.
    static bool s_loggedEngine = false;
    if (!s_loggedEngine) {
        s_loggedEngine = true;
        const QPaintEngine *engine = p.paintEngine();
        const int type = engine ? engine->type() : -1;
        const bool gpu = (type == QPaintEngine::OpenGL2);

        QString glRenderer;
        QString glVendor;
        QString glVersion;
        if (auto *ctx = QOpenGLContext::currentContext()) {
            if (auto *f = ctx->functions()) {
                const auto toStr = [](const GLubyte *v) -> QString {
                    return v ? QString::fromLatin1(reinterpret_cast<const char *>(v)) : QString();
                };
                glRenderer = toStr(f->glGetString(GL_RENDERER));
                glVendor = toStr(f->glGetString(GL_VENDOR));
                glVersion = toStr(f->glGetString(GL_VERSION));
            }
        }

        const QString mode = qEnvironmentVariable("NAIX_GPU_MODE", PreferencesDialog::gpuOpenGLMode());
        QString gpuLabel = glRenderer;
        if (mode == QLatin1String("software")) {
            // OpenGL por software: no es GPU real. Si es llvmpipe, mostrarlo claro.
            if (gpuLabel.isEmpty())
                gpuLabel = QStringLiteral("llvmpipe (software)");
            else if (gpuLabel.contains(QStringLiteral("llvmpipe"), Qt::CaseInsensitive))
                gpuLabel = QStringLiteral("llvmpipe (software OpenGL)");
            else
                gpuLabel = gpuLabel + QStringLiteral(" (software OpenGL)");
        }

        qInfo().noquote() << "[NaixStudioPaint] Render backend solicitado:"
                          << PreferencesDialog::renderBackend()
                          << "| gpu_mode:" << mode
                          << "| paint engine:" << type << (gpu ? "(OpenGL/GPU)" : "(software/otro)")
                          << "| canvas:" << (qobject_cast<QOpenGLWidget*>(target) ? "QOpenGLWidget" : "QWidget");

        if (!gpuLabel.isEmpty() || !glVendor.isEmpty() || !glVersion.isEmpty()) {
            qInfo().noquote() << "[NaixStudioPaint] OpenGL renderer:" << (gpuLabel.isEmpty() ? QStringLiteral("(desconocido)") : gpuLabel)
                              << "| vendor:" << (glVendor.isEmpty() ? QStringLiteral("(desconocido)") : glVendor)
                              << "| version:" << (glVersion.isEmpty() ? QStringLiteral("(desconocida)") : glVersion);
        }
    }
    p.fillRect(target->rect(), QColor(38, 38, 40));

    if (!m_document)
        return;

    if (m_compositeDirty) {
        m_compositeCache = m_document->compositeImage();
        m_compositeDirty = false;
    }
    // Con el radio apagado rebuildOnion se limita a tirar las calcas: si aquí se
    // filtrara el 0, quedarían pintadas encima del aplanado nuevo.
    if (m_onionDirty || m_onionFrame != m_document->currentFrameIndex())
        rebuildOnion();
    const QImage &composite = m_compositeCache;
    const QRectF canvasRect = m_document->canvasRect();
    const QRectF docRect = QRectF(documentToWidget(canvasRect.topLeft()),
                                  documentToWidget(canvasRect.bottomRight())).normalized();

    // Dibujar solo la porción visible del lienzo. Esto evita artefactos/overflow
    // visual al hacer mucho zoom (especialmente con QOpenGLWidget) y reduce trabajo.
    const QRectF viewRect(target->rect());
    const QRectF visibleCanvasRect = docRect.intersected(viewRect);
    if (visibleCanvasRect.isEmpty())
        return;

    const QRectF visibleWorld = QRectF(widgetToDocument(visibleCanvasRect.topLeft()),
                                       widgetToDocument(visibleCanvasRect.bottomRight())).normalized()
                                    .intersected(canvasRect);
    if (visibleWorld.isEmpty())
        return;

    const QRectF visibleDocRect = QRectF(documentToWidget(visibleWorld.topLeft()),
                                         documentToWidget(visibleWorld.bottomRight())).normalized();

    // Tablero de ajedrez alineado a la cuadrícula del mundo.
    const int checker = 10;
    p.save();
    p.setClipRect(visibleCanvasRect.toAlignedRect().adjusted(-1, -1, 1, 1));

    // Tablero de transparencia en coords de documento. Se usa un patrón
    // (1 draw) en lugar de miles de rectángulos: crítico para QOpenGLWidget.
    {
        static QImage s_checker;
        if (s_checker.isNull()) {
            s_checker = QImage(checker * 2, checker * 2, QImage::Format_RGB32);
            s_checker.fill(QColor(200, 200, 200));
            QPainter cp(&s_checker);
            cp.fillRect(0, 0, checker, checker, QColor(165, 165, 165));
            cp.fillRect(checker, checker, checker, checker, QColor(165, 165, 165));
            cp.end();
        }
        p.save();
        p.setTransform(docToWidgetTransform());
        p.fillRect(visibleWorld, QBrush(s_checker));
        p.restore();
    }

    // Dibujar solo la parte visible de la imagen compuesta.
    const QRectF srcRect(visibleWorld.topLeft() - canvasRect.topLeft(), visibleWorld.size());
    p.drawImage(visibleDocRect, composite, srcRect);

    // Las calcas van encima del aplanado: el fondo del documento forma parte de
    // su propio QImage, así que debajo no se verían.
    if (!m_onionPrev.isNull()) {
        p.drawImage(visibleDocRect, m_onionPrev, srcRect);
        p.drawImage(visibleDocRect, m_onionNext, srcRect);
    }

    // Contenido flotante (selección en "capa temporal"): se dibuja encima de
    // la capa sin modificar sus píxeles.
    if (m_document->hasFloatingSelection()) {
        p.save();
        // La selección/flotante se guarda en coordenadas de capa (imagen). Si la
        // capa tiene offset (herramienta Mover), hay que trasladarla al espacio
        // de documento para que el overlay coincida con lo que se ve.
        const Layer *al = m_document->activeLayer();
        const QPoint layerOff = al ? al->offset() : QPoint();
        QTransform w;
        w.translate(layerOff.x(), layerOff.y());
        w *= m_document->floatingTransform();
        w *= docToWidgetTransform();
        p.setTransform(w);
        p.drawImage(m_document->floatingOrigRect().topLeft(), m_document->floatingImage());
        p.restore();
    }
    p.restore();

    // Borde del lienzo.
    p.setPen(QColor(90, 90, 95));
    p.drawRect(docRect);

    drawSymmetryOverlay(p);
    drawPerspectiveOverlay(p);
    drawSelectionOverlay(p);

    // Overlay de la herramienta activa (transformación, lazo, pluma, …).
    if (m_toolManager && m_toolManager->currentTool())
        m_toolManager->currentTool()->drawOverlay(&p, this);

    // Cursor circular del pincel.
    if (m_toolManager && m_toolManager->showCursor() && !m_strokeActive) {
        const BrushSettings &bs = m_toolManager->brushSettings();
        const qreal r = bs.size() / 2.0 * m_zoom;
        const QPointF cursorPos = target->mapFromGlobal(QCursor::pos());
        if (QRectF(docRect).adjusted(-r, -r, r, r).contains(cursorPos)) {
            p.setPen(QPen(QColor(255, 255, 255, 220), 1.0));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(cursorPos, r, r);
        }
    }
}

void CanvasWidget::drawSymmetryOverlay(QPainter &p)
{
    if (!m_symmetry.enabled())
        return;

    const QPointF cw = documentToWidget(m_symmetry.center);
    p.setPen(QPen(QColor(0, 180, 255, 160), 1.0, Qt::DashLine));
    p.setBrush(Qt::NoBrush);

    if (m_symmetry.mirrorH) {
        p.drawLine(QPointF(cw.x(), 0), QPointF(cw.x(), height()));
    }
    if (m_symmetry.mirrorV) {
        p.drawLine(QPointF(0, cw.y()), QPointF(width(), cw.y()));
    }
    if (m_symmetry.radialSegments >= 2) {
        const qreal diag = qSqrt(width() * width() + height() * height());
        for (int k = 0; k < m_symmetry.radialSegments; ++k) {
            const qreal angle = k * 2.0 * M_PI / m_symmetry.radialSegments;
            const QPointF end(cw.x() + qCos(angle) * diag, cw.y() + qSin(angle) * diag);
            p.drawLine(cw, end);
        }
    }

    // Asa central arrastrable.
    p.setPen(QPen(QColor(0, 180, 255), 1.0));
    p.setBrush(QColor(0, 180, 255, 60));
    p.drawEllipse(cw, 6.0, 6.0);
}

void CanvasWidget::drawPerspectiveOverlay(QPainter &p)
{
    if (!m_perspective.enabled())
        return;

    const qreal diag = qSqrt(width() * width() + height() * height());
    QVector<QLineF> lines;
    m_perspective.guideLines(lines, diag * 2.0);

    p.setPen(QPen(QColor(120, 200, 120, 130), 1.0, Qt::DashLine));
    p.setBrush(Qt::NoBrush);
    for (const QLineF &l : lines) {
        const QPointF a = documentToWidget(l.p1());
        const QPointF b = documentToWidget(l.p2());
        p.drawLine(a, b);
    }

    // Puntos de fuga.
    for (const QPointF &vp : m_perspective.vanishingPoints()) {
        const QPointF vw = documentToWidget(vp);
        p.setPen(QPen(QColor(120, 200, 120), 1.0));
        p.setBrush(QColor(120, 200, 120, 70));
        p.drawEllipse(vw, 6.0, 6.0);
    }
}

QTransform CanvasWidget::docToWidgetTransform() const
{
    QTransform t;
    t.translate(width() / 2.0, height() / 2.0);
    t.scale(m_zoom, m_zoom);
    t.translate(-m_center.x(), -m_center.y());
    return t;
}

void CanvasWidget::drawSelectionOverlay(QPainter &p)
{
    if (!m_document || !m_document->hasSelection())
        return;

    const QRegion sel = m_document->selection();
    const QPolygonF quad = m_document->selectionQuad();
    const bool isQuad = quad.size() == 4;

    const QTransform docToWidget = docToWidgetTransform();

    p.save();
    p.setTransform(docToWidget);

    if (isQuad) {
        QPainterPath path;
        path.addPolygon(quad);
        p.fillPath(path, QColor(80, 160, 255, 40));
        p.setPen(QPen(QColor(80, 160, 255), 1.5 / m_zoom, Qt::DashLine));
        p.drawPath(path);
    } else {
        const QRect bounds = sel.boundingRect();
        const int w = bounds.width();
        const int h = bounds.height();

        // Reconstruir la máscara solo si la selección cambió.
        if (sel != m_selBorderSource) {
            m_selBorderSource = sel;
            m_selBorderCache = QPainterPath();

            // 1. Crear máscara QImage (Alpha8): 0 = fuera, 255 = dentro.
            //    Esto convierte la QRegion a memoria contigua para acceso O(1).
            m_selMaskCache = QImage(w, h, QImage::Format_Alpha8);
            m_selMaskCache.fill(0);
            {
                uchar *mask = m_selMaskCache.bits();
                const int maskStride = m_selMaskCache.bytesPerLine();
                const auto rects = sel.rects();
                for (const QRect &r : rects) {
                    const int rx0 = r.left() - bounds.left();
                    const int ry0 = r.top() - bounds.top();
                    for (int ry = 0; ry < r.height(); ++ry) {
                        uchar *row = mask + (ry0 + ry) * maskStride;
                        for (int rx = rx0; rx < rx0 + r.width(); ++rx)
                            row[rx] = 255;
                    }
                }
            }

            // 2. Rellenar overlay con la máscara directamente.
            //    (Se dibuja abajo con drawImage, así que aquí solo borde.)

            // 3. Detección de borde: píxel está dentro Y tiene al menos un
            //    vecino fuera. Acceso O(1) por píxel, sin QRegion::contains().
            {
                const uchar *mask = m_selMaskCache.constBits();
                const int ms = m_selMaskCache.bytesPerLine();
                const int bx = bounds.left();
                const int by = bounds.top();

                auto inMask = [&](int rx, int ry) -> bool {
                    if (rx < 0 || ry < 0 || rx >= w || ry >= h) return false;
                    return mask[ry * ms + rx] != 0;
                };

                // Un píxel es borde si está seleccionado y algún vecino
                // ortogonal no lo está.
                auto isBorder = [&](int rx, int ry) -> bool {
                    return inMask(rx, ry)
                        && (!inMask(rx, ry - 1) || !inMask(rx, ry + 1)
                            || !inMask(rx - 1, ry) || !inMask(rx + 1, ry));
                };

                // Escanear filas: segmentos horizontales de píxeles de borde.
                for (int ry = 0; ry < h; ++ry) {
                    int rx = 0;
                    while (rx < w) {
                        while (rx < w && !isBorder(rx, ry))
                            ++rx;
                        if (rx >= w) break;
                        const int x0 = rx;
                        while (rx < w && isBorder(rx, ry))
                            ++rx;
                        m_selBorderCache.moveTo(x0 + bx, ry + by);
                        m_selBorderCache.lineTo(rx + bx, ry + by);
                    }
                }

                // Escanear columnas: segmentos verticales.
                for (int rx = 0; rx < w; ++rx) {
                    int ry = 0;
                    while (ry < h) {
                        while (ry < h && !isBorder(rx, ry))
                            ++ry;
                        if (ry >= h) break;
                        const int y0 = ry;
                        while (ry < h && isBorder(rx, ry))
                            ++ry;
                        m_selBorderCache.moveTo(rx + bx, y0 + by);
                        m_selBorderCache.lineTo(rx + bx, ry + by);
                    }
                }
            }
        }

        // Relleno semitransparente (QRegion clip es rápido para esto).
        p.setClipRegion(sel);
        p.fillRect(QRectF(bounds), QColor(80, 160, 255, 40));
        p.setClipping(false);
        // Dibujar borde punteado.
        p.setPen(QPen(QColor(80, 160, 255), 1.5 / m_zoom, Qt::DashLine));
        p.drawPath(m_selBorderCache);
    }

    p.restore();

    // Manejadores cuando una herramienta de transformación de selección está
    // activa (Selección o Lazo): esquinas y puntos medios (escalar/deformar),
    // tanto en rectángulos como en selecciones deformadas.
    const bool showHandles = m_toolManager
        && (m_toolManager->currentToolId() == ToolManager::ToolId::Select
            || m_toolManager->currentToolId() == ToolManager::ToolId::Lasso);
    if (showHandles) {
        QVector<QPointF> handles;
        if (isQuad) {
            handles = { quad[0], quad[1], quad[2], quad[3] };
            handles += { (quad[0] + quad[1]) / 2.0, (quad[1] + quad[2]) / 2.0,
                         (quad[2] + quad[3]) / 2.0, (quad[3] + quad[0]) / 2.0 };
        } else {
            const QRectF r = QRectF(m_document->selectionBounds());
            handles = {
                r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft(),
                QPointF(r.center().x(), r.top()), QPointF(r.right(), r.center().y()),
                QPointF(r.center().x(), r.bottom()), QPointF(r.left(), r.center().y()),
            };
        }
        p.setPen(QPen(QColor(255, 255, 255), 1.0));
        p.setBrush(QColor(80, 160, 255));
        for (const QPointF &h : handles)
            p.drawRect(QRectF(documentToWidget(h).x() - 3.5, documentToWidget(h).y() - 3.5, 7, 7));
    }
}

void CanvasWidget::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::RightButton) {
        emit contextMenuRequested(event->globalPosition().toPoint());
        event->accept();
        return;
    }
    handlePress(event->pos(), 1.0, event->button(), event->modifiers());
    event->accept();
}

void CanvasWidget::mouseMoveEvent(QMouseEvent *event)
{
    handleMove(event->pos(), m_lastPressure, event->buttons(), event->modifiers());
    // handleMove/handlers ya marcan update cuando hace falta (pan/drag de guías).
    if (m_strokeActive) {
        if (m_view) m_view->update(); else update();
    }
    event->accept();
}

void CanvasWidget::mouseReleaseEvent(QMouseEvent *event)
{
    handleRelease(event->pos(), event->button(), event->modifiers());
    event->accept();
}

void CanvasWidget::tabletEvent(QTabletEvent *event)
{
    if (event->type() == QEvent::TabletPress) {
        handlePress(event->position(), event->pressure(), event->button(), event->modifiers());
        event->accept();
    } else if (event->type() == QEvent::TabletMove) {
        handleMove(event->position(), event->pressure(),
                   event->buttons() | (event->pressure() > 0.0 ? Qt::LeftButton : Qt::NoButton),
                   event->modifiers());
        event->accept();
    } else if (event->type() == QEvent::TabletRelease) {
        handleRelease(event->position(), event->button(), event->modifiers());
        event->accept();
    }
}

void CanvasWidget::wheelEvent(QWheelEvent *event)
{
    const QPointF anchorDoc = widgetToDocument(event->position());
    const qreal factor = event->angleDelta().y() > 0 ? 1.15 : 1.0 / 1.15;
    const qreal newZoom = qBound<qreal>(0.02, m_zoom * factor, 64.0);
    // El punto bajo el cursor debe permanecer fijo en pantalla:
    // center' = anchor - (anchor - center) * (zoom / newZoom).
    const qreal applied = m_zoom / newZoom;
    m_center = anchorDoc - (anchorDoc - m_center) * applied;
    m_zoom = newZoom;
    emit zoomChanged(m_zoom);
    emit viewChanged();
    if (m_view) m_view->update(); else update();
    event->accept();
}

void CanvasWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    emit viewChanged();
}

void CanvasWidget::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        m_spaceHeld = true;
        m_ctrlSpaceHeld = event->modifiers().testFlag(Qt::ControlModifier);
        if (!m_strokeActive)
            setCursor(m_ctrlSpaceHeld ? Qt::SizeVerCursor : Qt::OpenHandCursor);
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void CanvasWidget::keyReleaseEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        m_spaceHeld = false;
        m_ctrlSpaceHeld = false;
        if (!m_strokeActive)
            setCursor(m_toolManager ? m_toolManager->currentCursor() : Qt::CrossCursor);
        event->accept();
        return;
    }
    QWidget::keyReleaseEvent(event);
}

void CanvasWidget::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls()) {
        for (const QUrl &url : event->mimeData()->urls()) {
            if (url.isLocalFile()) {
                const QString path = url.toLocalFile();
                const QString ext = QFileInfo(path).suffix().toLower();
                if (!ext.isEmpty()
                    && QStringLiteral("png,jpg,jpeg,bmp,gif,webp,tiff,tif,kra,clip").contains(ext)) {
                    event->acceptProposedAction();
                    return;
                }
            }
        }
    }
}

void CanvasWidget::dropEvent(QDropEvent *event)
{
    QStringList paths;
    for (const QUrl &url : event->mimeData()->urls()) {
        if (url.isLocalFile())
            paths.append(url.toLocalFile());
    }
    if (!paths.isEmpty())
        emit filesDropped(paths);
    event->accept();
}

} // namespace nsp
