#pragma once

#include <QWidget>
#include <QVector>

namespace nsp {

/// Rueda de herramientas emergente al hacer clic derecho sobre el lienzo
/// (estilo Krita). Dibuja los ítems en círculo; clic = activar.
class RadialMenu : public QWidget {
    Q_OBJECT
public:
    explicit RadialMenu(QWidget *parent = nullptr);

    void addAction(const QString &text, const QIcon &icon,
                   const std::function<void()> &callback);
    void clear();

public slots:
    void showAt(const QPoint &globalPos);

signals:
    void closed();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    struct Entry {
        QString text;
        QIcon icon;
        std::function<void()> callback;
        QPointF center; // en coords del widget
    };

    int indexAt(const QPointF &pos) const;
    void recompute();

    QVector<Entry> m_entries;
    int m_hoverIndex = -1;
    qreal m_radius = 80.0;
    qreal m_itemRadius = 30.0;
};

} // namespace nsp
