#include "ui/AnimationDock.h"

#include "core/Document.h"
#include "core/Layer.h"
#include "ui/Icons.h"
#include "ui/PreferencesDialog.h"

#include <QAbstractScrollArea>
#include <QApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

namespace nsp {

namespace {

constexpr int kAnchoCelda = 76;
constexpr int kAltoNumero = 16;
constexpr int kMargen = 6;
constexpr int kAltoCelda = kAltoNumero + 54 + kMargen * 2 + 4;

QToolButton *herramienta(const QIcon &icono, const QString &texto)
{
    auto *btn = new QToolButton;
    btn->setIcon(icono);
    btn->setAutoRaise(true);
    btn->setIconSize(QSize(20, 20));
    btn->setToolTip(texto);
    btn->setAccessibleName(texto);
    return btn;
}

/// Damero del tamaño justo para la miniatura: es el hueco del documento, no el
/// de la celda, así que el marco de transparencia no se come el margen negro.
QPixmap damero(const QSize &t, const QColor &claro, const QColor &oscuro)
{
    QPixmap pm(t);
    pm.fill(claro);
    QPainter p(&pm);
    p.setPen(Qt::NoPen);
    p.setBrush(oscuro);
    const int paso = 8;
    for (int y = 0; y * paso < t.height(); ++y)
        for (int x = 0; x * paso < t.width(); ++x)
            if ((x + y) % 2)
                p.drawRect(x * paso, y * paso, paso - 1, paso - 1);
    p.end();
    return pm;
}

/// Huella del mazo de un fotograma. Con la revisión y el buffer de cada capa
/// por su orden se pilla lo que pinta rehacer la miniatura: que alguien haya
/// pintado, que haya cambiado el orden, que se haya ocultado una capa o que el
/// fotograma se haya quedado vacío. Lo que no cambia el dibujo —el nombre—
/// tampoco la mueve, y está bien que sea así.
quint64 firmaDelMazo(const QVector<Layer> &capas, int ancho, int alto)
{
    quint64 h = 1469598103934665603ull;
    auto meter = [&h](quint64 v) {
        h ^= v;
        h *= 1099511628211ull;
    };
    meter(quint64(ancho) << 32 | quint64(quint32(alto)));
    for (const Layer &capa : capas) {
        meter(quint64(capa.id()));
        meter(quint64(capa.revision()));
        meter(quint64(quintptr(capa.image().constBits())));
        meter(capa.visible() ? 1ull : 0ull);
        meter(capa.isFolder() ? 1ull : 0ull);
    }
    return h;
}

} // namespace

FrameStrip::FrameStrip(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(false);
    setMinimumHeight(kAltoCelda);
    setMaximumHeight(kAltoCelda);
    setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
}

void FrameStrip::setDocument(Document *document)
{
    m_document = document;
    invalidar();
}

void FrameStrip::invalidar()
{
    m_miniaturas.clear();
    update();
}

QSize FrameStrip::sizeHint() const
{
    const int n = m_document ? m_document->frameCount() : 0;
    return QSize(qMax(n, 1) * kAnchoCelda, kAltoCelda);
}

QRect FrameStrip::rectCelda(int index) const
{
    return QRect(index * kAnchoCelda, 0, kAnchoCelda, kAltoCelda);
}

QRect FrameStrip::rectMiniatura(int index) const
{
    return rectCelda(index).adjusted(kMargen, kAltoNumero + 2, -kMargen, -kMargen);
}

int FrameStrip::celdaEn(const QPoint &pos) const
{
    if (!m_document || pos.y() < 0 || pos.y() >= kAltoCelda)
        return -1;
    const int index = pos.x() / kAnchoCelda;
    if (index < 0 || index >= m_document->frameCount())
        return -1;
    return index;
}

const QPixmap &FrameStrip::miniatura(int index)
{
    static QPixmap vacia;
    if (!m_document)
        return vacia;

    const QRect caja = rectMiniatura(index);
    const quint64 firma = firmaDelMazo(m_document->frame(index).layers,
                                       m_document->width(), m_document->height());
    const auto guardada = m_miniaturas.constFind(index);
    if (guardada != m_miniaturas.constEnd() && guardada->firma == firma
        && guardada->pixmap.size() == caja.size())
        return guardada->pixmap;

    const QImage compuesto = m_document->compositeFrame(index);
    QImage ajuste = compuesto.scaled(caja.size(), Qt::KeepAspectRatio,
                                     Qt::SmoothTransformation);
    if (ajuste.isNull())
        ajuste = QImage(caja.size(), QImage::Format_ARGB32);

    const bool claro = Icons::themeRef() != QLatin1String("dark");
    QPixmap pm = damero(ajuste.size(),
                        claro ? QColor(236, 236, 240) : QColor(80, 80, 86),
                        claro ? QColor(210, 210, 218) : QColor(64, 64, 70));
    QPainter p(&pm);
    p.drawImage(0, 0, ajuste);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(claro ? QColor(158, 158, 166) : QColor(92, 92, 98), 1));
    p.drawRect(0, 0, pm.width() - 1, pm.height() - 1);
    p.end();

    m_miniaturas.insert(index, Guardada{pm, firma});
    return m_miniaturas.constFind(index).value().pixmap;
}

void FrameStrip::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, false);
    if (!m_document)
        return;

    const QColor texto = palette().color(QPalette::WindowText);
    const QColor resaltado = palette().color(QPalette::Highlight);
    const int actual = m_document->currentFrameIndex();
    const QRect visible = rect();

    for (int i = 0; i < m_document->frameCount(); ++i) {
        const QRect celda = rectCelda(i);
        if (!celda.intersects(visible))
            continue;
        const bool activo = i == actual;

        if (activo) {
            p.fillRect(celda, QColor(resaltado.red(), resaltado.green(),
                                     resaltado.blue(), 40));
            p.fillRect(QRect(celda.left(), 0, 3, celda.height()), resaltado);
        }

        p.setPen(activo ? resaltado.lighter(130) : texto);
        QFont fuente = p.font();
        fuente.setBold(activo);
        p.setFont(fuente);
        p.drawText(QRect(celda.left() + kMargen, 0, kAnchoCelda - 2 * kMargen, kAltoNumero),
                   Qt::AlignLeft | Qt::AlignVCenter, QString::number(i + 1));

        const QPixmap &mini = miniatura(i);
        const QRect caja = rectMiniatura(i);
        p.drawPixmap(caja.left() + (caja.width() - mini.width()) / 2,
                     caja.top() + (caja.height() - mini.height()) / 2, mini);

        // La exposición de más de un golpe se avisa con su número: si no, dos
        // fotogramas iguales seguidos parecen uno solo.
        const int duracion = m_document->frameDuration(i);
        if (duracion > 1) {
            const QRect sello(celda.right() - 20, caja.top() + 2, 18, 14);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setPen(Qt::NoPen);
            p.setBrush(resaltado);
            p.drawRoundedRect(sello, 3, 3);
            p.setPen(QColor(255, 255, 255));
            QFont chica = p.font();
            chica.setPointSizeF(8.0);
            chica.setBold(true);
            p.setFont(chica);
            p.drawText(sello, Qt::AlignCenter, QString::number(duracion));
            p.setRenderHint(QPainter::Antialiasing, false);
            p.setFont(fuente);
        }
    }
}

void FrameStrip::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        const int index = celdaEn(event->pos());
        if (index >= 0)
            emit frameSelected(index);
    }
    QWidget::mousePressEvent(event);
}

void FrameStrip::mouseMoveEvent(QMouseEvent *event)
{
    if (event->buttons() & Qt::LeftButton) {
        const int index = celdaEn(event->pos());
        if (index >= 0 && (!m_document || index != m_document->currentFrameIndex()))
            emit frameSelected(index);
    }
    QWidget::mouseMoveEvent(event);
}

void FrameStrip::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        const int index = celdaEn(event->pos());
        if (index >= 0)
            emit exposureRequested(index);
    }
    QWidget::mouseDoubleClickEvent(event);
}

void FrameStrip::wheelEvent(QWheelEvent *event)
{
    const int pasos = event->angleDelta().y();
    if (pasos == 0)
        return;
    // La tira corre en horizontal, así que la rueda vertical mueve su barra.
    if (m_area) {
        QScrollBar *barra = m_area->horizontalScrollBar();
        barra->setValue(barra->value() - pasos / 120 * kAnchoCelda);
    }
    event->accept();
}

// ---------------------------------------------------------------------------

AnimationDock::AnimationDock(QWidget *parent)
    : QDockWidget(parent)
{
    setWindowTitle(QStringLiteral("Animación"));
    setObjectName(QStringLiteral("animationDock"));

    auto *container = new QWidget(this);
    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(4);
    setWidget(container);

    buildToolbar();

    m_scroll = new QScrollArea(container);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setWidgetResizable(true);
    m_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_strip = new FrameStrip;
    m_strip->setArea(m_scroll);
    m_scroll->setWidget(m_strip);
    layout->addWidget(m_scroll, 1);

    // De uno en uno y rearmando: así el golpe que se dispara siempre es el del
    // fotograma que hay en pantalla, con su exposición, y no hay que contar.
    m_tick = new QTimer(this);
    m_tick->setSingleShot(true);
    connect(m_tick, &QTimer::timeout, this, &AnimationDock::onTick);

    connect(m_strip, &FrameStrip::frameSelected, this, &AnimationDock::onStripSelection);
    connect(m_strip, &FrameStrip::exposureRequested, this, &AnimationDock::onExposureRequested);
}

void AnimationDock::buildToolbar()
{
    auto *layout = qobject_cast<QVBoxLayout *>(widget()->layout());
    auto *fila = new QHBoxLayout();
    fila->setSpacing(2);

    m_fpsSpin = new QSpinBox;
    m_fpsSpin->setRange(1, 60);
    m_fpsSpin->setSuffix(QStringLiteral(" fps"));
    m_fpsSpin->setValue(PreferencesDialog::animationFps());
    m_fpsSpin->setToolTip(QStringLiteral("Fotogramas por segundo de la reproducción"));
    connect(m_fpsSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &AnimationDock::onFpsChanged);

    m_firstBtn = herramienta(Icons::firstFrame(), QStringLiteral("Primer fotograma"));
    m_prevBtn = herramienta(Icons::prevFrame(), QStringLiteral("Fotograma anterior (,)"));
    m_playBtn = herramienta(Icons::play(), QStringLiteral("Reproducir (Alt+P)"));
    m_playBtn->setCheckable(true);
    m_nextBtn = herramienta(Icons::nextFrame(), QStringLiteral("Fotograma siguiente (.)"));
    m_lastBtn = herramienta(Icons::lastFrame(), QStringLiteral("Último fotograma"));

    m_addBtn = herramienta(Icons::frameAdd(), QStringLiteral("Añadir fotograma"));
    m_duplicateBtn = herramienta(Icons::frameDuplicate(), QStringLiteral("Duplicar fotograma"));
    m_clearBtn = herramienta(Icons::frameClear(), QStringLiteral("Vaciar el fotograma actual"));
    m_removeBtn = herramienta(Icons::frameDelete(), QStringLiteral("Eliminar fotograma"));

    connect(m_firstBtn, &QToolButton::clicked, this, &AnimationDock::goFirst);
    connect(m_prevBtn, &QToolButton::clicked, this, &AnimationDock::goPrevious);
    connect(m_playBtn, &QToolButton::clicked, this, &AnimationDock::togglePlay);
    connect(m_nextBtn, &QToolButton::clicked, this, &AnimationDock::goNext);
    connect(m_lastBtn, &QToolButton::clicked, this, &AnimationDock::goLast);
    connect(m_addBtn, &QToolButton::clicked, this, &AnimationDock::addFrame);
    connect(m_duplicateBtn, &QToolButton::clicked, this, &AnimationDock::duplicateFrame);
    connect(m_clearBtn, &QToolButton::clicked, this, &AnimationDock::clearFrame);
    connect(m_removeBtn, &QToolButton::clicked, this, &AnimationDock::removeFrame);

    m_position = new QLabel(QStringLiteral("1 / 1"));
    m_position->setMinimumWidth(52);

    // Cebolla: un botón que se enciende y un radio de 1 a 3 fotogramas por
    // lado. El radio se recuerda aunque se apague, que es como se usa.
    m_onionBtn = herramienta(Icons::onion(),
                             QStringLiteral("Cebolla: los fotogramas de al lado, de calca"));
    m_onionBtn->setCheckable(true);
    m_onionBtn->setChecked(PreferencesDialog::onionSkin());
    m_onionSpin = new QSpinBox;
    m_onionSpin->setRange(1, 3);
    m_onionSpin->setPrefix(QStringLiteral("×"));
    m_onionSpin->setValue(qBound(1, PreferencesDialog::onionRadius(), 3));
    m_onionSpin->setEnabled(m_onionBtn->isChecked());
    m_onionSpin->setToolTip(QStringLiteral("Fotogramas de calca por lado"));
    connect(m_onionBtn, &QToolButton::toggled, this, &AnimationDock::onOnionToggled);
    connect(m_onionSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &AnimationDock::onOnionRadiusChanged);

    fila->addWidget(m_fpsSpin);
    fila->addSpacing(6);
    fila->addWidget(m_firstBtn);
    fila->addWidget(m_prevBtn);
    fila->addWidget(m_playBtn);
    fila->addWidget(m_nextBtn);
    fila->addWidget(m_lastBtn);
    fila->addSpacing(6);
    fila->addWidget(m_addBtn);
    fila->addWidget(m_duplicateBtn);
    fila->addWidget(m_clearBtn);
    fila->addWidget(m_removeBtn);
    fila->addSpacing(6);
    fila->addWidget(m_onionBtn);
    fila->addWidget(m_onionSpin);
    fila->addStretch(1);
    fila->addWidget(m_position);
    layout->addLayout(fila);
}

void AnimationDock::setDocument(Document *document)
{
    if (m_playing)
        togglePlay();
    m_document = document;
    m_strip->setDocument(document);
    refresh();
}

void AnimationDock::applyTheme()
{
    if (!m_playing)
        m_playBtn->setIcon(Icons::play());
    else
        m_playBtn->setIcon(Icons::pause());
    m_firstBtn->setIcon(Icons::firstFrame());
    m_prevBtn->setIcon(Icons::prevFrame());
    m_nextBtn->setIcon(Icons::nextFrame());
    m_lastBtn->setIcon(Icons::lastFrame());
    m_addBtn->setIcon(Icons::frameAdd());
    m_duplicateBtn->setIcon(Icons::frameDuplicate());
    m_clearBtn->setIcon(Icons::frameClear());
    m_removeBtn->setIcon(Icons::frameDelete());
    m_onionBtn->setIcon(Icons::onion());
    m_strip->invalidar();
}

void AnimationDock::refresh()
{
    m_strip->invalidar();
    updateUiState();
}

void AnimationDock::onContentChanged()
{
    m_strip->update();
}

void AnimationDock::updateUiState()
{
    const int n = m_document ? m_document->frameCount() : 0;
    const int actual = m_document ? m_document->currentFrameIndex() : 0;

    m_position->setText(QStringLiteral("%1 / %2").arg(actual + 1).arg(n));
    m_firstBtn->setEnabled(actual > 0);
    m_prevBtn->setEnabled(actual > 0);
    m_nextBtn->setEnabled(actual < n - 1);
    m_lastBtn->setEnabled(actual < n - 1);
    m_playBtn->setEnabled(n > 1);
    m_removeBtn->setEnabled(n > 1);
    m_duplicateBtn->setEnabled(m_document != nullptr);
    m_clearBtn->setEnabled(m_document != nullptr);
    m_strip->updateGeometry();
}

void AnimationDock::ponerFotograma(int index)
{
    if (!m_document || index == m_document->currentFrameIndex())
        return;
    m_document->setCurrentFrame(index);
    m_strip->update();
    updateUiState();
    if (m_playing)
        armarTick();
    emit frameChanged(index);
}

void AnimationDock::onStripSelection(int index)
{
    ponerFotograma(index);
}

void AnimationDock::onExposureRequested(int index)
{
    if (!m_document)
        return;
    bool aceptado = false;
    const int ticks = QInputDialog::getInt(this, QStringLiteral("Exposición"),
                                           QStringLiteral("Golpes que permanece en pantalla:"),
                                           qMax(1, m_document->frameDuration(index)),
                                           1, 60, 1, &aceptado);
    if (!aceptado)
        return;
    m_document->setFrameDuration(index, ticks);
    m_strip->update();
}

void AnimationDock::onFpsChanged(int value)
{
    PreferencesDialog::setAnimationFps(value);
    if (m_playing)
        armarTick();
}

int AnimationDock::onionRadius() const
{
    return m_onionBtn && m_onionBtn->isChecked() ? m_onionSpin->value() : 0;
}

void AnimationDock::onOnionToggled(bool on)
{
    PreferencesDialog::setOnionSkin(on);
    m_onionSpin->setEnabled(on);
    emit onionChanged(on ? m_onionSpin->value() : 0);
}

void AnimationDock::onOnionRadiusChanged(int value)
{
    PreferencesDialog::setOnionRadius(value);
    if (m_onionBtn->isChecked())
        emit onionChanged(value);
}

int AnimationDock::fps() const
{
    return m_fpsSpin ? m_fpsSpin->value() : 12;
}

void AnimationDock::setFps(int fps)
{
    if (!m_fpsSpin)
        return;
    // Sin señal: lo que llega es la cadencia del archivo que se acaba de abrir,
    // no una voluntad del usuario. Si se emitiera, `onFpsChanged` lo guardaría
    // en las preferencias y la próxima animación del programa arrancaría con la
    // velocidad de un GIF cualquiera.
    const QSignalBlocker silencio(m_fpsSpin);
    m_fpsSpin->setValue(qBound(1, fps, 60));
    if (m_playing)
        armarTick();
}

void AnimationDock::armarTick()
{
    if (!m_document || m_document->frameCount() < 2)
        return;
    const int duracion = qMax(1, m_document->frameDuration(m_document->currentFrameIndex()));
    const qreal ms = duracion * 1000.0 / qMax(1, fps());
    m_tick->start(qMax<qint64>(16, qRound64(ms)));
}

void AnimationDock::onTick()
{
    if (!m_document || m_document->frameCount() < 2)
        return;
    // Vuelve al principio al llegar al final: una animación se mira en bucle.
    ponerFotograma((m_document->currentFrameIndex() + 1) % m_document->frameCount());
}

void AnimationDock::togglePlay()
{
    m_playing = !m_playing;
    m_playBtn->setIcon(m_playing ? Icons::pause() : Icons::play());
    m_playBtn->setChecked(m_playing);
    if (m_playing)
        armarTick();
    else
        m_tick->stop();
}

void AnimationDock::goFirst()
{
    ponerFotograma(0);
}

void AnimationDock::goPrevious()
{
    if (m_document)
        ponerFotograma(m_document->currentFrameIndex() - 1);
}

void AnimationDock::goNext()
{
    if (m_document)
        ponerFotograma(m_document->currentFrameIndex() + 1);
}

void AnimationDock::goLast()
{
    if (m_document)
        ponerFotograma(m_document->frameCount() - 1);
}

void AnimationDock::addFrame()
{
    if (!m_document)
        return;
    if (m_playing)
        togglePlay();
    m_document->addFrame();
    const int index = m_document->currentFrameIndex();
    m_strip->invalidar();
    updateUiState();
    emit frameChanged(index);
}

void AnimationDock::duplicateFrame()
{
    if (!m_document)
        return;
    if (m_playing)
        togglePlay();
    m_document->duplicateFrame(m_document->currentFrameIndex());
    m_strip->invalidar();
    updateUiState();
    emit frameChanged(m_document->currentFrameIndex());
}

void AnimationDock::clearFrame()
{
    if (!m_document)
        return;
    if (m_playing)
        togglePlay();
    m_document->clearFrame(m_document->currentFrameIndex());
    m_strip->update();
}

void AnimationDock::removeFrame()
{
    if (!m_document || m_document->frameCount() < 2)
        return;
    if (m_playing)
        togglePlay();
    const int index = m_document->currentFrameIndex();
    m_document->removeFrame(index);
    m_strip->invalidar();
    updateUiState();
    emit frameChanged(m_document->currentFrameIndex());
}

} // namespace nsp
