#pragma once

#include <QDockWidget>
#include <QColor>

class QPushButton;

namespace nsp {

class ColorDock : public QDockWidget {
    Q_OBJECT
public:
    explicit ColorDock(QWidget *parent = nullptr);

    QColor currentColor() const { return m_color; }
    QColor secondaryColor() const { return m_secondaryColor; }

public slots:
    void setColor(const QColor &color);
    void setSecondaryColor(const QColor &color);

signals:
    void colorChanged(const QColor &color);
    void secondaryColorChanged(const QColor &color);

private slots:
    void pickCustomColor();
    void pickSecondaryColor();
    void swatchClicked(const QColor &color);

private:
    QColor m_color = QColor(20, 20, 25);
    QColor m_secondaryColor = QColor(255, 255, 255);
    QPushButton *m_currentButton = nullptr;
    QPushButton *m_secondaryButton = nullptr;
};

} // namespace nsp
