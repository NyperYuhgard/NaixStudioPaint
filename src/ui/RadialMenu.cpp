#include "ui/RadialMenu.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>

namespace nsp {

RadialMenu::RadialMenu(QWidget *parent)
    : QWidget(parent, Qt::FramelessWindowHint | Qt::Popup | Qt::WindowStaysOnTopHint)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
}

void RadialMenu::addAction(const QString &text, const QIcon &icon,
                           const std::function<void()> &callback)
{
    Entry e;
    e.text = text;
    e.icon = icon;
    e.callback = callback;
    m_entries.append(e);
    recompute();
}

void RadialMenu::clear()
{
    m_entries.clear();
    recompute();
}

void RadialMenu::recompute()
{
    const int n = m_entries.size();
    const qreal size = n <= 1 ? m_radius * 2.0 + 80 : (m_radius + m_itemRadius + 20) * 2.0;
    resize(size, size);

    const QPointF center(size / 2.0, size / 2.0);
    if (n == 1) {
        m_entries[0].center = center;
    } else {
        for (int i = 0; i < n; ++i) {
            const qreal angle = -M_PI / 2.0 + i * 2.0 * M_PI / n;
            m_entries[i].center = QPointF(center.x() + qCos(angle) * m_radius,
                                          center.y() + qSin(angle) * m_radius);
        }
    }
}

void RadialMenu::showAt(const QPoint &globalPos)
{
    if (m_entries.isEmpty()) {
        hide();
        return;
    }
    recompute();
    move(globalPos.x() - width() / 2, globalPos.y() - height() / 2);
    m_hoverIndex = -1;
    show();
    raise();
}

int RadialMenu::indexAt(const QPointF &pos) const
{
    for (int i = 0; i < m_entries.size(); ++i) {
        if (QLineF(pos, m_entries[i].center).length() <= m_itemRadius + 4.0)
            return i;
    }
    return -1;
}

void RadialMenu::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    // Fondo circular translúcido.
    const QPointF c(width() / 2.0, height() / 2.0);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(30, 30, 34, 230));
    p.drawEllipse(c, m_radius + m_itemRadius + 14, m_radius + m_itemRadius + 14);

    // Una sola vez: escalado dentro del bucle, cada etiqueta sale más pequeña
    // que la anterior.
    QFont labelFont = p.font();
    labelFont.setPointSizeF(labelFont.pointSizeF() * 0.85);
    p.setFont(labelFont);

    for (int i = 0; i < m_entries.size(); ++i) {
        const Entry &e = m_entries[i];
        const bool hover = i == m_hoverIndex;

        // La pastilla va algo más clara que el disco y con un borde fino; si
        // no, la ranura se confunde con el fondo.
        p.setPen(QPen(hover ? QColor(190, 220, 255, 200) : QColor(140, 140, 150, 150), 1));
        p.setBrush(hover ? QColor(80, 160, 255, 230) : QColor(70, 72, 80, 235));
        p.drawEllipse(e.center, m_itemRadius, m_itemRadius);

        if (!e.icon.isNull()) {
            const int iconSize = static_cast<int>(m_itemRadius * 1.15);
            const QPixmap pm = e.icon.pixmap(iconSize, iconSize);
            p.drawPixmap(QPointF(e.center.x() - iconSize / 2.0,
                                 e.center.y() - iconSize / 2.0 - 4.0),
                         pm);
        }

        p.setPen(Qt::white);
        p.drawText(QRectF(e.center.x() - m_itemRadius * 1.2,
                          e.center.y() + m_itemRadius * 0.45,
                          m_itemRadius * 2.4, 18),
                   Qt::AlignHCenter | Qt::AlignTop, e.text);
    }
}

void RadialMenu::mouseMoveEvent(QMouseEvent *event)
{
    const int idx = indexAt(event->pos());
    if (idx != m_hoverIndex) {
        m_hoverIndex = idx;
        update();
    }
}

void RadialMenu::leaveEvent(QEvent *event)
{
    Q_UNUSED(event)
    m_hoverIndex = -1;
    update();
}

void RadialMenu::mousePressEvent(QMouseEvent *event)
{
    const int idx = indexAt(event->pos());
    if (idx < 0) {
        hide();
        emit closed();
        return;
    }
    hide();
    emit closed();
    const std::function<void()> cb = m_entries[idx].callback;
    if (cb)
        cb();
}

} // namespace nsp
