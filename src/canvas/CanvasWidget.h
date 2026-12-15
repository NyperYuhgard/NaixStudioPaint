#pragma once

#include "canvas/PerspectiveGuide.h"
#include "canvas/StrokeSmoother.h"
#include "canvas/SymmetrySettings.h"

#include <QPainterPath>
#include <QRegion>
#include <QWidget>
#include <QPointer>

namespace nsp {

class Document;
class ToolManager;
class GLCanvasView;

/// Lienzo de dibujo. Según preferencias:
/// - CPU: QWidget raster (rápido/compatible)
/// - GPU + OpenGL nativo: QOpenGLWidget (hardware)
/// - GPU + OpenGL forzado: QOpenGLWidget con software OpenGL (emulado)
class CanvasWidget : public QWidget {
    Q_OBJECT
    friend class GLCanvasView;
public:
    explicit CanvasWidget(QWidget *parent = nullptr);

    void setDocument(Document *document);
    Document *document() const { return m_document; }

    /// Algo ha cambiado el contenido compuesto fuera del propio widget
    /// (undo/redo, capas, acciones de menú): invalida la caché y repinta.
    void notifyDocumentChanged();

    void setToolManager(ToolManager *manager);
    ToolManager *toolManager() const { return m_toolManager; }

    /// Convierte coordenadas del widget a coordenadas de documento (mundo).
    QPointF widgetToDocument(const QPointF &pos) const;
    QPointF documentToWidget(const QPointF &pos) const;

    /// Área que ocupa el documento en coordenadas de widget (con zoom/paneo),
    /// normalizada. Sirve para posicionar overlays que deben seguir al lienzo.
    QRectF documentVisibleRect() const;

    void zoomIn();
    void zoomOut();
    void zoomToFit();
    void zoomActualSize();
    void setZoom(qreal zoom);
    qreal zoomFactor() const { return m_zoom; }

    /// Desplaza la cámara en coordenadas de widget (para paneo por la mano).
    void panBy(const QPointF &widgetDelta);

    SymmetrySettings &symmetry() { return m_symmetry; }
    const SymmetrySettings &symmetry() const { return m_symmetry; }

    PerspectiveGuide &perspective() { return m_perspective; }
    const PerspectiveGuide &perspective() const { return m_perspective; }

    /// Fuerza del estabilizador (0-100).
    int stabilizerStrength() const { return m_smoother.strength(); }
    void setStabilizerStrength(int strength);

    /// Tolerancia de snap del trazo a las guías de perspectiva (px de widget).
    void setSnapTolerance(qreal tolerance) { m_snapTolerance = qMax<qreal>(0.0, tolerance); }

    /// Cebolla: los fotogramas de al lado teñidos, dibujados encima del actual.
    /// Radio 0 la apaga; 1, 2 y 3 son los fotogramas por lado que se enseñan.
    void setOnionRadius(int radius);
    int onionRadius() const { return m_onionRadius; }

    /// Es lo que avisa de que los fotogramas de al lado han cambiado: un paso
    /// atrás o un lienzo nuevo. Cambiar de fotograma no hace falta avisarlo, se
    /// ve solo.
    void invalidateOnion() { m_onionDirty = true; }

    QSize minimumSizeHint() const override;

signals:
    void zoomChanged(qreal factor);
    /// El usuario pulsó el botón derecho; coordenada global para la rueda.
    void contextMenuRequested(const QPoint &globalPos);
    /// Archivo(s) de imagen soltados sobre el lienzo.
    void filesDropped(const QStringList &paths);
    /// Cambió la transformación del lienzo (zoom, paneo o redimensionado).
    void viewChanged();
    /// Cambió lo pintado: hay que recomponer y repintar. Es el aviso que escucha
    /// la lista de capas para rehacer las miniaturas que hayan quedado viejas.
    void contentChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void paintCanvas(QWidget *target);
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void tabletEvent(QTabletEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    enum class DragTarget {
        None,
        Pan,
        DragZoom,
        SymmetryCenter,
        SymmetryAxisH,
        SymmetryAxisV,
        PerspectiveHorizon,
        PerspectiveVP
    };

    void handlePress(const QPointF &widgetPos, qreal pressure, Qt::MouseButton button,
                     Qt::KeyboardModifiers modifiers = Qt::NoModifier);
    void handleMove(const QPointF &widgetPos, qreal pressure, Qt::MouseButtons buttons,
                    Qt::KeyboardModifiers modifiers = Qt::NoModifier);
    void handleRelease(const QPointF &widgetPos, Qt::MouseButton button,
                       Qt::KeyboardModifiers modifiers = Qt::NoModifier);

    QPointF applySnap(const QPointF &worldPos) const;
    DragTarget hitTestGuides(const QPointF &widgetPos, int *index = nullptr) const;

    /// Imán horizontal: pega `raw` al centro X del lienzo si entra en la zona
    /// de captura; ya pegado, solo se suelta si se supera la zona de salida.
    qreal magnetAxisX(qreal raw);
    qreal magnetAxisY(qreal raw);

    void drawSymmetryOverlay(QPainter &p);
    void drawPerspectiveOverlay(QPainter &p);
    void drawSelectionOverlay(QPainter &p);

    /// Transformación documento -> widget (zoom + centro).
    QTransform docToWidgetTransform() const;

    Document *m_document = nullptr;
    ToolManager *m_toolManager = nullptr;
    QWidget *m_view = nullptr; // QWidget (CPU) o QOpenGLWidget (GPU)

    qreal m_zoom = 1.0;
    QPointF m_center;      ///< Centro del documento visible (coords de mundo).
    QPointF m_lastPanPos;
    bool m_spaceHeld = false;
    bool m_ctrlSpaceHeld = false;

    bool m_strokeActive = false;
    QPointF m_lastDocPos;
    qreal m_lastPressure = 1.0;

    DragTarget m_dragTarget = DragTarget::None;
    int m_dragIndex = -1;
    QPointF m_dragLastWidget;
    QPointF m_dragStartDoc;

    StrokeSmoother m_smoother;
    SymmetrySettings m_symmetry;
    PerspectiveGuide m_perspective;
    qreal m_snapTolerance = 12.0;
    bool m_magnetX = false;
    bool m_magnetY = false;

    QPainterPath m_selBorderCache;
    QRegion m_selBorderSource;
    QImage m_selMaskCache; ///< Alpha8 mask para detección de borde O(1).

    /// Composición de capas entre repaints: zoom/paneo/guías no la tocan, así
    /// que se recomponen solo cuando algo pinta sobre el documento.
    QImage m_compositeCache;
    bool m_compositeDirty = true;

    /// Las dos calcas de la cebolla, ya teñidas y acumuladas: se rehacen al
    /// cambiar de fotograma, no en cada repaint.
    void rebuildOnion();
    QImage m_onionPrev;
    QImage m_onionNext;
    int m_onionRadius = 0;
    int m_onionFrame = -1;
    bool m_onionDirty = true;
};

} // namespace nsp
