#include "ui/CarbonPaperOverlay.h"

#include "canvas/CanvasWidget.h"
#include "ui/Icons.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QSlider>
#include <QStandardPaths>
#include <QStyle>
#include <QToolButton>

namespace nsp {

namespace {

/// Ajusta `img` centrado dentro de `area` conservando la proporción.
QRectF fitImageIn(const QSizeF &img, const QRectF &area)
{
    if (area.isEmpty() || img.isEmpty())
        return area;
    const qreal scale = qMin(area.width() / img.width(), area.height() / img.height());
    const QSizeF scaled = img * scale;
    return QRectF(area.center().x() - scaled.width() / 2.0,
                  area.center().y() - scaled.height() / 2.0,
                  scaled.width(), scaled.height());
}

} // namespace

// ---------------------------------------------------------------------------
// CarbonPaperControlBar
// ---------------------------------------------------------------------------

CarbonPaperControlBar::CarbonPaperControlBar(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("carbonBar"));
    setStyleSheet(QStringLiteral("QToolButton { padding: 2px; }"));
    setFixedHeight(34);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(8, 2, 8, 2);
    layout->setSpacing(6);

    layout->addWidget(new QLabel(QStringLiteral("Papel carbón"), this));

    m_opacitySlider = new QSlider(Qt::Horizontal, this);
    m_opacitySlider->setRange(10, 100);
    m_opacitySlider->setFixedWidth(110);
    m_opacitySlider->setToolTip(QStringLiteral("Opacidad de la hoja y de la imagen"));
    layout->addWidget(m_opacitySlider);

    m_opacityLabel = new QLabel(this);
    m_opacityLabel->setMinimumWidth(34);
    layout->addWidget(m_opacityLabel);

    layout->addStretch(1);

    auto makeButton = [this](const QIcon &icon, const QString &tip) {
        auto *button = new QToolButton(this);
        button->setIcon(icon);
        button->setIconSize(QSize(17, 17));
        button->setAutoRaise(true);
        button->setToolTip(tip);
        button->setCursor(Qt::PointingHandCursor);
        return button;
    };

    m_loadButton = makeButton(Icons::imageFrame(),
                              QStringLiteral("Cargar imagen de referencia"));
    m_mirrorButton = makeButton(Icons::symmetry(), QStringLiteral("Espejo horizontal"));
    m_mirrorButton->setCheckable(true);
    m_lockButton = makeButton(Icons::lock(),
                              QStringLiteral("Bloquear clics: calcar por el lienzo (Ctrl+Shift+T)"));
    m_lockButton->setCheckable(true);
    m_closeButton = makeButton(style()->standardIcon(QStyle::SP_TitleBarCloseButton),
                               QStringLiteral("Ocultar hoja"));

    layout->addWidget(m_loadButton);
    layout->addWidget(m_mirrorButton);
    layout->addWidget(m_lockButton);
    layout->addWidget(m_closeButton);

    connect(m_opacitySlider, &QSlider::valueChanged, this, [this](int value) {
        const int percent = qBound(10, value, 100);
        m_opacityLabel->setText(QStringLiteral("%1 %").arg(percent));
        emit opacityChanged(percent);
    });
    connect(m_mirrorButton, &QToolButton::toggled,
            this, &CarbonPaperControlBar::mirrorToggled);
    connect(m_lockButton, &QToolButton::toggled,
            this, &CarbonPaperControlBar::passThroughToggled);
    connect(m_loadButton, &QToolButton::clicked,
            this, &CarbonPaperControlBar::loadRequested);
    connect(m_closeButton, &QToolButton::clicked,
            this, &CarbonPaperControlBar::closeRequested);
}

void CarbonPaperControlBar::setOpacityPercent(int percent)
{
    const int p = qBound(10, percent, 100);
    m_opacitySlider->setValue(p);
    m_opacityLabel->setText(QStringLiteral("%1 %").arg(p));
}

void CarbonPaperControlBar::setMirrored(bool mirrored)
{
    m_mirrorButton->setChecked(mirrored);
}

void CarbonPaperControlBar::setPassThrough(bool passThrough)
{
    m_lockButton->setChecked(passThrough);
}

void CarbonPaperControlBar::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    // Un QWidget con paintEvent propio no pinta el fondo que le pondría un
    // `background:` del stylesheet: hay que dibujarlo aquí o la barra deja
    // pasar el tablero de transparencia del lienzo. Se saca el color de la
    // paleta para que el texto siga legible con el tema oscuro.
    const QColor panel = palette().color(QPalette::Window);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(palette().color(QPalette::Dark), 1));
    p.setBrush(QColor(panel.red(), panel.green(), panel.blue(), 245));
    p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 4, 4);
}

void CarbonPaperControlBar::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
        return;
    m_dragging = true;
    m_lastGlobalPos = event->globalPosition().toPoint();
    setCursor(Qt::SizeAllCursor);
    event->accept();
}

void CarbonPaperControlBar::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_dragging)
        return;
    const QPoint g = event->globalPosition().toPoint();
    const QPoint delta = g - m_lastGlobalPos;
    m_lastGlobalPos = g;
    if (delta.isNull())
        return;
    QWidget *parent = parentWidget();
    const QPoint newPos = pos() + delta;
    if (parent)
        move(qBound(0, newPos.x(), qMax(0, parent->width() - width())),
             qBound(0, newPos.y(), qMax(0, parent->height() - height())));
    else
        move(newPos);
    emit moved(pos());
    event->accept();
}

void CarbonPaperControlBar::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
        return;
    m_dragging = false;
    setCursor(Qt::ArrowCursor);
    event->accept();
}

// ---------------------------------------------------------------------------
// CarbonPaperOverlay
// ---------------------------------------------------------------------------

CarbonPaperOverlay::CarbonPaperOverlay(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_TranslucentBackground);

    m_bar = new CarbonPaperControlBar(parentWidget());
    m_bar->adjustSize();

    auto *canvas = qobject_cast<CanvasWidget *>(parentWidget());
    if (canvas) {
        connect(canvas, &CanvasWidget::viewChanged, this, &CarbonPaperOverlay::syncGeometry);
        syncGeometry();
    }

    connect(m_bar, &CarbonPaperControlBar::opacityChanged,
            this, [this](int percent) {
                m_opacityPercent = percent;
                update();
                saveSettings();
            });
    connect(m_bar, &CarbonPaperControlBar::mirrorToggled,
            this, [this](bool mirrored) {
                m_mirrored = mirrored;
                update();
                saveSettings();
            });
    connect(m_bar, &CarbonPaperControlBar::passThroughToggled,
            this, &CarbonPaperOverlay::setPassThrough);
    connect(m_bar, &CarbonPaperControlBar::loadRequested,
            this, &CarbonPaperOverlay::loadImage);
    connect(m_bar, &CarbonPaperControlBar::closeRequested,
            this, [this]() {
                setPassThrough(false);
                setVisible(false);
            });
    connect(m_bar, &CarbonPaperControlBar::moved,
            this, [this](const QPoint &pos) {
                m_barPos = pos;
                saveSettings();
            });

    restoreSettings();
    syncGeometry();
    m_bar->raise();
}

void CarbonPaperOverlay::setVisible(bool visible)
{
    QWidget::setVisible(visible);
    if (m_bar)
        m_bar->setVisible(visible);
    if (visible) {
        syncGeometry();
        m_bar->raise();
    }
}

void CarbonPaperOverlay::loadImage()
{
    QSettings settings;
    QString dir = settings.value(QStringLiteral("carbon/lastDir")).toString();
    if (dir.isEmpty())
        dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QString file = QFileDialog::getOpenFileName(
        this, QStringLiteral("Cargar imagen de referencia"), dir,
        QStringLiteral("Imágenes (*.png *.jpg *.jpeg *.bmp *.webp *.gif *.pbm);;Todos los archivos (*)"));
    if (file.isEmpty())
        return;
    loadImageFromPath(file);
}

void CarbonPaperOverlay::loadImageFromPath(const QString &path)
{
    QImageReader reader(path);
    const QImage image = reader.read();
    if (image.isNull()) {
        QMessageBox::warning(this, QStringLiteral("Papel carbón"),
                             QStringLiteral("No se pudo cargar la imagen:\n%1").arg(path));
        return;
    }
    m_image = image;
    m_imagePath = path;
    QSettings settings;
    settings.setValue(QStringLiteral("carbon/image"), path);
    settings.setValue(QStringLiteral("carbon/lastDir"), QFileInfo(path).absolutePath());
    update();
}

void CarbonPaperOverlay::applyPassThrough(bool enable)
{
    if (m_passThrough == enable)
        return;
    m_passThrough = enable;
    // Solo la hoja se vuelve transparente al ratón (la barra siempre responde).
    setAttribute(Qt::WA_TransparentForMouseEvents, enable);
    update();
}

void CarbonPaperOverlay::setPassThrough(bool enable)
{
    if (m_passThrough != enable) {
        applyPassThrough(enable);
        m_bar->setPassThrough(enable);
        emit passThroughChanged(m_passThrough);
        saveSettings();
    }
}

void CarbonPaperOverlay::syncGeometry()
{
    auto *canvas = qobject_cast<CanvasWidget *>(parentWidget());
    if (!canvas)
        return;

    m_fullDocRect = canvas->documentVisibleRect().normalized();
    const QRectF visibleDoc = m_fullDocRect.intersected(QRectF(canvas->rect()));
    setGeometry(visibleDoc.toAlignedRect());

    if (m_bar) {
        const QRect cr = canvas->rect();
        const QPoint clamped(qBound(0, m_barPos.x(), qMax(0, cr.width() - m_bar->width())),
                             qBound(0, m_barPos.y(), qMax(0, cr.height() - m_bar->height())));
        m_bar->move(clamped);
    }
    update();
}

void CarbonPaperOverlay::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    const qreal opacity = qBound(0.1, m_opacityPercent / 100.0, 1.0);

    QPainter p(this);
    // Papel translúcido: el lienzo se ve a través.
    p.fillRect(rect(), QColor(255, 255, 255, qRound(150.0 * opacity)));

    if (!m_image.isNull() && !m_fullDocRect.isEmpty()) {
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        const QRectF fit = fitImageIn(m_image.size(), m_fullDocRect)
                               .translated(m_imageOffset)
                               .translated(-QPointF(pos()));
        p.setOpacity(opacity);  // la opacidad afecta también a la imagen
        if (m_mirrored)
            p.drawImage(QRectF(fit.left() + fit.width(), fit.top(),
                               -fit.width(), fit.height()),
                        m_image);
        else
            p.drawImage(fit, m_image);
        p.setOpacity(1.0);
    }

    // Borde de la hoja.
    p.setPen(QPen(QColor(70, 70, 90, 190), 1, Qt::DashLine));
    p.drawRect(rect().adjusted(0, 0, -1, -1));
}

void CarbonPaperOverlay::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
        return;
    m_nudging = true;
    m_lastGlobalPos = event->globalPosition().toPoint();
    setCursor(Qt::SizeAllCursor);
    event->accept();
}

void CarbonPaperOverlay::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_nudging)
        return;
    const QPoint g = event->globalPosition().toPoint();
    const QPoint delta = g - m_lastGlobalPos;
    m_lastGlobalPos = g;
    if (delta.isNull())
        return;
    m_imageOffset += delta;
    update();
    event->accept();
}

void CarbonPaperOverlay::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton || !m_nudging)
        return;
    m_nudging = false;
    setCursor(Qt::ArrowCursor);
    saveSettings();
    event->accept();
}

void CarbonPaperOverlay::saveSettings()
{
    QSettings settings;
    settings.setValue(QStringLiteral("carbon/opacity"), m_opacityPercent);
    settings.setValue(QStringLiteral("carbon/mirror"), m_mirrored);
    settings.setValue(QStringLiteral("carbon/offset"), m_imageOffset);
    settings.setValue(QStringLiteral("carbon/barpos"), m_barPos);
}

void CarbonPaperOverlay::restoreSettings()
{
    QSettings settings;
    m_opacityPercent = qBound(10, settings.value(QStringLiteral("carbon/opacity"), 80).toInt(),
                              100);
    m_mirrored = settings.value(QStringLiteral("carbon/mirror"), false).toBool();
    m_imageOffset = settings.value(QStringLiteral("carbon/offset"), QPoint()).toPoint();
    m_barPos = settings.value(QStringLiteral("carbon/barpos"), QPoint(12, 12)).toPoint();

    m_bar->setOpacityPercent(m_opacityPercent);
    m_bar->setMirrored(m_mirrored);

    m_imagePath = settings.value(QStringLiteral("carbon/image")).toString();
    if (!m_imagePath.isEmpty())
        loadImageFromPath(m_imagePath);
}

} // namespace nsp