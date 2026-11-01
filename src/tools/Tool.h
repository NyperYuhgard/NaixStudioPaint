#pragma once

#include <QColor>
#include <QPointF>
#include <QtCore/Qt>

class QPainter;

namespace nsp {

class CanvasWidget;

/// Datos de un evento de entrada del puntero sobre el lienzo, en
/// coordenadas de documento (píxeles de la imagen).
struct ToolEvent {
    QPointF pos;           ///< Posición en coordenadas de documento.
    QPointF lastPos;       ///< Posición previa en coordenadas de documento.
    qreal pressure = 1.0;  ///< Presión del lápiz (0..1), 1.0 para mouse.
    bool leftPressed = false;
    bool rightPressed = false;
    bool firstPress = false;
    Qt::KeyboardModifiers modifiers = Qt::NoModifier;
};

/// Interfaz base de una herramienta. Los eventos llegan en coordenadas
/// de documento ya transformadas por el CanvasWidget.
class Tool {
public:
    virtual ~Tool() = default;

    /// Nombre visible de la herramienta (para el tooltip).
    virtual QString name() const = 0;

    /// El cursor Qt que debe mostrarse en el lienzo.
    virtual Qt::CursorShape cursor() const { return Qt::CrossCursor; }

    /// Al presionar el botón izquierdo.
    virtual void beginStroke(class CanvasWidget *canvas, const ToolEvent &event) = 0;

    /// Durante el arrastre.
    virtual void continueStroke(class CanvasWidget *canvas, const ToolEvent &event) = 0;

    /// Al soltar el botón.
    virtual void endStroke(class CanvasWidget *canvas, const ToolEvent &event) = 0;

    /// false para herramientas que no pintan (selección, cuentagotas) y por
    /// tanto funcionan aunque la capa activa esté bloqueada.
    virtual bool requiresUnlockedLayer() const { return true; }

    /// Overlay dibujado encima del lienzo (p en coordenadas de widget).
    /// Por defecto no dibuja nada; usada por transformación, lazo, pluma, …
    virtual void drawOverlay(QPainter *painter, const CanvasWidget *canvas) const
    {
        Q_UNUSED(painter)
        Q_UNUSED(canvas)
    }

    /// Comando de teclado del lienzo (R para rotar, Enter para cerrar lazo…).
    /// Devuelve true si la herramienta consumió la tecla.
    virtual bool keyCommand(CanvasWidget *canvas, int key, Qt::KeyboardModifiers modifiers)
    {
        Q_UNUSED(canvas)
        Q_UNUSED(key)
        Q_UNUSED(modifiers)
        return false;
    }
};

} // namespace nsp
