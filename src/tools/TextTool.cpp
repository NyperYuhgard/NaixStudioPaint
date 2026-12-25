#include "tools/TextTool.h"

#include "canvas/CanvasWidget.h"
#include "core/Document.h"
#include "core/Layer.h"
#include "tools/ToolManager.h"

#include <QColorDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFontComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>

namespace nsp {

void TextTool::beginStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    Q_UNUSED(event)
    if (!canvas || !canvas->document())
        return;
    Document *doc = canvas->document();
    Layer *layer = doc->activeLayer();
    if (!layer || layer->locked())
        return;

    QDialog dlg(canvas);
    dlg.setWindowTitle(QStringLiteral("Insertar texto"));
    QFormLayout *form = new QFormLayout(&dlg);

    QPlainTextEdit *textEdit = new QPlainTextEdit(&dlg);
    textEdit->setPlaceholderText(QStringLiteral("Escribe el texto aquí..."));
    textEdit->setMinimumHeight(90);
    form->addRow(QStringLiteral("Texto:"), textEdit);

    QFontComboBox *fontCombo = new QFontComboBox(&dlg);
    QFont initial = fontCombo->currentFont();
    initial.setPointSize(32);
    fontCombo->setCurrentFont(initial);
    form->addRow(QStringLiteral("Fuente:"), fontCombo);

    QSpinBox *sizeSpin = new QSpinBox(&dlg);
    sizeSpin->setRange(6, 512);
    sizeSpin->setValue(32);
    sizeSpin->setSuffix(QStringLiteral(" px"));
    form->addRow(QStringLiteral("Tamaño:"), sizeSpin);

    // Color inicial: el color actual del pincel.
    QColor color = canvas->toolManager() ? canvas->toolManager()->brushSettings().color()
                                         : QColor(Qt::black);
    QPushButton *colorBtn = new QPushButton(QStringLiteral("Elegir..."), &dlg);
    auto updateColorBtn = [&]() {
        const QString hex = color.name(QColor::HexArgb);
        colorBtn->setStyleSheet(QStringLiteral("background:%1;").arg(color.name()));
        colorBtn->setText(hex);
    };
    updateColorBtn();
    QObject::connect(colorBtn, &QPushButton::clicked, &dlg, [&]() {
        const QColor picked = QColorDialog::getColor(color, &dlg, QStringLiteral("Color del texto"),
                                                     QColorDialog::ShowAlphaChannel);
        if (picked.isValid()) {
            color = picked;
            updateColorBtn();
        }
    });
    form->addRow(QStringLiteral("Color:"), colorBtn);

    QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    if (dlg.exec() != QDialog::Accepted)
        return;

    const QString text = textEdit->toPlainText();
    if (text.trimmed().isEmpty())
        return;

    QFont font = fontCombo->currentFont();
    font.setPixelSize(sizeSpin->value());
    font.setStyleStrategy(QFont::PreferAntialias);

    // Medir el texto para saber el rectángulo a pintar.
    QFontMetrics fm(font);
    const QRect textRect = fm.boundingRect(QRect(0, 0, 100000, 100000),
                                           Qt::AlignLeft | Qt::AlignTop | Qt::TextExpandTabs,
                                           text);
    if (textRect.isEmpty())
        return;

    // La posición del clic está en coordenadas de capa (documento - offset).
    // Pintamos en la imagen de la capa, así que usamos esas coords directamente.
    const QPoint topLeft = event.pos.toPoint();

    doc->pushUndo();
    QPainter p(&layer->image());
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    p.setPen(color);
    p.setFont(font);
    // Ajustamos para que topLeft sea la esquina superior izquierda visual.
    const QPoint drawPos(topLeft.x() - textRect.left(), topLeft.y() - textRect.top());
    p.drawText(QRect(drawPos.x(), drawPos.y(), textRect.width() + 4, textRect.height() + 4),
               Qt::AlignLeft | Qt::AlignTop | Qt::TextExpandTabs, text);
    p.end();

    canvas->notifyDocumentChanged();
}

void TextTool::continueStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    Q_UNUSED(canvas)
    Q_UNUSED(event)
}

void TextTool::endStroke(CanvasWidget *canvas, const ToolEvent &event)
{
    Q_UNUSED(canvas)
    Q_UNUSED(event)
}

} // namespace nsp
