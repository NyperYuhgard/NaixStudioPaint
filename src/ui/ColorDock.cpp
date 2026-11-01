#include "ui/ColorDock.h"

#include <QColorDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace nsp {

ColorDock::ColorDock(QWidget *parent)
    : QDockWidget(parent)
{
    setWindowTitle(QStringLiteral("Color"));
    setObjectName(QStringLiteral("colorDock"));

    auto *container = new QWidget(this);
    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(6);

    // Botón grande con el color actual.
    m_currentButton = new QPushButton(QStringLiteral("Abrir selector…"), this);
    m_currentButton->setMinimumHeight(36);
    connect(m_currentButton, &QPushButton::clicked, this, &ColorDock::pickCustomColor);
    layout->addWidget(m_currentButton);

    // Botón del color secundario (para degradados).
    m_secondaryButton = new QPushButton(QStringLiteral("Secundario"), this);
    m_secondaryButton->setMinimumHeight(28);
    connect(m_secondaryButton, &QPushButton::clicked, this, &ColorDock::pickSecondaryColor);
    layout->addWidget(m_secondaryButton);

    auto *title = new QLabel(QStringLiteral("Paleta"), this);
    layout->addWidget(title);

    // Paleta de muestra con colores habituales para arte digital.
    auto *grid = new QGridLayout;
    const QList<QColor> palette = {
        QColor(255, 255, 255), QColor(200, 200, 200), QColor(150, 150, 150),
        QColor(100, 100, 100), QColor(50, 50, 50), QColor(10, 10, 10),
        QColor(255, 0, 0), QColor(255, 120, 0), QColor(255, 220, 0),
        QColor(120, 220, 0), QColor(0, 200, 120), QColor(0, 160, 255),
        QColor(80, 60, 220), QColor(180, 40, 200), QColor(255, 90, 160),
        QColor(200, 130, 90),
    };
    int col = 0;
    int row = 0;
    for (const QColor &c : palette) {
        auto *swatch = new QPushButton(this);
        swatch->setFixedSize(28, 28);
        swatch->setAutoFillBackground(true);
        QPalette pal = swatch->palette();
        pal.setColor(QPalette::Button, c);
        swatch->setPalette(pal);
        swatch->setCursor(Qt::PointingHandCursor);
        swatch->setToolTip(c.name());
        connect(swatch, &QPushButton::clicked, this, [this, c]() { swatchClicked(c); });
        grid->addWidget(swatch, row, col);
        ++col;
        if (col >= 4) {
            col = 0;
            ++row;
        }
    }
    layout->addLayout(grid);
    layout->addStretch(1);

    setWidget(container);
    setColor(m_color);
    setSecondaryColor(m_secondaryColor);
}

void ColorDock::setColor(const QColor &color)
{
    m_color = color;
    QString style = QStringLiteral(
        "QPushButton { background-color: %1; color: %2; border: 1px solid #666; }")
                        .arg(color.name(QColor::HexArgb))
                        .arg(color.lightness() > 128 ? QStringLiteral("#111")
                                                     : QStringLiteral("#fff"));
    m_currentButton->setStyleSheet(style);
}

void ColorDock::pickCustomColor()
{
    const QColor picked = QColorDialog::getColor(m_color, this, QStringLiteral("Elegir color"));
    if (picked.isValid())
        swatchClicked(picked);
}

void ColorDock::swatchClicked(const QColor &color)
{
    setColor(color);
    emit colorChanged(color);
}

void ColorDock::setSecondaryColor(const QColor &color)
{
    m_secondaryColor = color;
    QString style = QStringLiteral(
        "QPushButton { background-color: %1; color: %2; border: 1px solid #666; }")
                        .arg(color.name(QColor::HexArgb))
                        .arg(color.lightness() > 128 ? QStringLiteral("#111")
                                                     : QStringLiteral("#fff"));
    m_secondaryButton->setStyleSheet(style);
}

void ColorDock::pickSecondaryColor()
{
    const QColor picked = QColorDialog::getColor(m_secondaryColor, this,
                                                  QStringLiteral("Elegir color secundario"));
    if (picked.isValid()) {
        setSecondaryColor(picked);
        emit secondaryColorChanged(picked);
    }
}

} // namespace nsp
