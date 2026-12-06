#include "ui/LayerDock.h"

#include "core/Document.h"
#include "core/Layer.h"
#include "ui/Icons.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QDropEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSlider>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

namespace nsp {
namespace {

/// Lo que guarda cada fila además del texto: el puesto en el mazo, el
/// identificador estable, si está bloqueada y su etiqueta de color. El índice
/// vale para la foto actual del documento; el identificador es lo que permite
/// reconocer la fila después de moverla.
enum Role {
    IndexRole = Qt::UserRole + 1,
    IdRole = Qt::UserRole + 2,
    LockedRole = Qt::UserRole + 3,
    TagRole = Qt::UserRole + 4,
    VisibleRole = Qt::UserRole + 5,
    FolderRole = Qt::UserRole + 6,
    DepthRole = Qt::UserRole + 7,
    AlphaLockedRole = Qt::UserRole + 8,
    ClippedRole = Qt::UserRole + 9
};

/// Ancho de las tres columnas: el ojo, la miniatura y el nombre. La lista no
/// usa la indentación del árbol (se comería el hueco del ojo), así que la
/// profundidad la marca la flechita de la carpeta, que se dibuja aquí, y un
/// sangrado que corre la miniatura y el nombre a la vez.
constexpr int kMiniatura = 40;
/// La columna del ojo y lo que se pinta dentro. El SVG de la cara deja aire
/// por arriba y por abajo, así que con 20 px la silueta se ve de 17×12: con 16
/// quedaba un puntito imposible de acertar.
constexpr int kAnchoOjo = 32;
constexpr int kOjo = 20;
constexpr int kAnchoMiniatura = 46;
constexpr int kAnchoFlecha = 18;
constexpr int kSangrado = 16;
/// Cuatro niveles se distinguen; a partir de ahí solo se ganaría hueco muerto.
constexpr int kSangradoMaximo = 4;

/// Lo que entra por la izquierda una fila de la profundidad dada.
int sangrado(int profundidad)
{
    return kSangrado * qMin(profundidad, kSangradoMaximo);
}

struct Etiqueta {
    const char *nombre;
    QColor color;
};

const Etiqueta kEtiquetas[] = {
    {"Azul", QColor(48, 92, 196)},
    {"Rojo", QColor(198, 58, 58)},
    {"Verde", QColor(52, 150, 82)},
    {"Amarillo", QColor(222, 186, 40)},
    {"Naranja", QColor(226, 130, 42)},
    {"Rosa", QColor(214, 96, 172)},
    {"Morado", QColor(130, 84, 190)},
    {"Gris", QColor(140, 142, 148)}
};

/// Damero de fondo de la miniatura: lo que no está pintado tiene que parecer
/// transparente, no negro.
QPixmap damero(const QColor &claro, const QColor &oscuro)
{
    QPixmap pm(kMiniatura, kMiniatura);
    pm.fill(claro);
    QPainter p(&pm);
    p.setPen(Qt::NoPen);
    p.setBrush(oscuro);
    const int paso = kMiniatura / 5;
    for (int y = 0; y < 5; ++y)
        for (int x = 0; x < 5; ++x)
            if ((x + y) % 2)
                p.drawRect(x * paso, y * paso, paso - 1, paso - 1);
    p.end();
    return pm;
}

/// Triángulo de carpeta abierta o cerrada, pegado a la izquierda del nombre y
/// con el mismo sangrado que él. Las capas sueltas no lo llevan.
void dibujarFlecha(QPainter *p, const QRect &fila, const QColor &tinta, bool abierta)
{
    const int c = fila.center().y();
    const int x = fila.left() + kAnchoFlecha / 2 + 1;
    QPolygonF tri;
    if (abierta)
        tri << QPointF(x - 4, c - 2) << QPointF(x + 4, c - 2) << QPointF(x, c + 4);
    else
        tri << QPointF(x - 2, c - 4) << QPointF(x - 2, c + 4) << QPointF(x + 4, c);
    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);
    p->setPen(Qt::NoPen);
    p->setBrush(tinta);
    p->drawPolygon(tri);
    p->restore();
}

void juntarExpandidas(QTreeWidgetItem *item, QSet<qint64> &ids)
{
    for (int i = 0; i < item->childCount(); ++i) {
        QTreeWidgetItem *hijo = item->child(i);
        if (hijo->childCount() > 0 && hijo->isExpanded())
            ids.insert(hijo->data(0, IdRole).toLongLong());
        juntarExpandidas(hijo, ids);
    }
}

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

/// El SVG del icono teñido de un color, conservando su silueta. Hace falta para
/// el candado de la fila seleccionada: su tinta es la del texto normal y sobre
/// el resaltado no se lee.
QPixmap tenir(const QIcon &icono, const QSize &tam, const QColor &color)
{
    QPixmap pm = icono.pixmap(tam);
    QPainter p(&pm);
    p.setCompositionMode(QPainter::CompositionMode_SourceIn);
    p.fillRect(pm.rect(), color);
    p.end();
    return pm;
}

} // namespace

/// Pinta el ojo, la flecha de la carpeta, el candado y el velo de color. La
/// miniatura y el nombre salen de los datos del item; el resto se dibuja aquí
/// porque no es texto ni icono de columna.
class LayerRowDelegate : public QStyledItemDelegate {
public:
    explicit LayerRowDelegate(QTreeWidget *tree, QObject *parent = nullptr)
        : QStyledItemDelegate(parent), m_tree(tree)
    {
    }

    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option,
                          const QModelIndex &index) const override
    {
        if (index.column() != 2)
            return nullptr;
        return QStyledItemDelegate::createEditor(parent, option, index);
    }

    void paint(QPainter *p, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        const int columna = index.column();
        QStyleOptionViewItem opt = option;

        // Lo que entra por la izquierda en esta fila: la miniatura se corre esa
        // distancia y el nombre va detrás, pegado. El ojo no se mueve, que es lo
        // que mantiene la columna de los ojos en su línea.
        const int sangria = sangrado(index.data(DepthRole).toInt());
        // La columna de la miniatura trae reservado el hueco del sangrado más
        // hondo de la lista; cada fila recupera a la izquierda lo que no usa, y
        // por eso una capa suelta no gana un vacío entre su miniatura y su
        // nombre.
        const int reserva = m_tree ? m_tree->columnWidth(1) - kAnchoMiniatura : 0;

        const QColor etiqueta = index.data(TagRole).value<QColor>();
        if (etiqueta.isValid() && !(opt.state & QStyle::State_Selected)) {
            QColor velo = etiqueta;
            velo.setAlpha(58);
            p->save();
            p->setPen(Qt::NoPen);
            p->setBrush(velo);
            p->drawRect(option.rect);
            p->restore();
        }

        if (opt.state & QStyle::State_Selected) {
            // El fondo de la selección lo pinta el estilo sobre opt.rect, que
            // aquí se encoge por el sangrado y por el hueco del candado: se
            // rellena la fila entera antes, o al resaltado le faltaría un trozo.
            p->fillRect(option.rect, opt.palette.color(QPalette::Highlight));
        }

        if (columna == 1) {
            opt.rect.setLeft(opt.rect.left() + sangria);
        } else if (columna == 2) {
            // Hueco para la flecha a la izquierda y para el candado a la
            // derecha: el nombre se ajusta entre medias y nunca se pisa.
            opt.rect.setLeft(opt.rect.left() + sangria - reserva);
            opt.rect.adjust(kAnchoFlecha + 4, 0, -20, 0);
        }
        QStyledItemDelegate::paint(p, opt, index);

        if (columna == 0) {
            const QIcon ojo = index.data(VisibleRole).toBool() ? Icons::eyeOpen()
                                                                : Icons::eyeClosed();
            // Centrado en la columna entera, que es también lo que se pica. Se
            // saca del ancho y no de `center()`, que redondea a la izquierda.
            const QRect hueco(option.rect.left() + (option.rect.width() - kOjo) / 2,
                              option.rect.center().y() - kOjo / 2, kOjo, kOjo);
            if (opt.state & QStyle::State_Selected) {
                // La tinta del SVG es la del texto normal; sobre el resaltado
                // hay que cambiarla o el ojo se hunde en el azul.
                p->drawPixmap(hueco.topLeft(),
                              tenir(ojo, hueco.size(),
                                    opt.palette.color(QPalette::HighlightedText)));
            } else {
                ojo.paint(p, hueco);
            }
            return;
        }
        if (columna != 2)
            return;

        QTreeWidgetItem *fila = m_tree ? m_tree->itemFromIndex(index) : nullptr;
        if (fila && index.data(FolderRole).toBool() && fila->childCount() > 0) {
            const QColor tinta = (opt.state & QStyle::State_Selected)
                                     ? opt.palette.color(QPalette::HighlightedText)
                                     : opt.palette.color(QPalette::WindowText);
            QRect hueco = option.rect;
            hueco.setLeft(hueco.left() + sangria - reserva);
            hueco.setWidth(kAnchoFlecha);
            dibujarFlecha(p, hueco, tinta, fila->isExpanded());
        }
        int right = option.rect.right() - 17;
        if (index.data(LockedRole).toBool()) {
            const QRect hueco(QPoint(right, option.rect.center().y() - 7), QSize(14, 14));
            if (opt.state & QStyle::State_Selected)
                p->drawPixmap(hueco.topLeft(), tenir(Icons::lock(), hueco.size(),
                                                     opt.palette.color(QPalette::HighlightedText)));
            else
                Icons::lock().paint(p, hueco);
            right -= 16;
        }
        if (index.data(AlphaLockedRole).toBool()) {
            // Marca de alfa bloqueado.
            const QRect hueco(QPoint(right, option.rect.center().y() - 7), QSize(14, 14));
            p->save();
            const QColor tinta = (opt.state & QStyle::State_Selected)
                                     ? opt.palette.color(QPalette::HighlightedText)
                                     : opt.palette.color(QPalette::WindowText);
            p->setPen(QPen(tinta, 1.0));
            p->setBrush(Qt::NoBrush);
            p->drawRect(hueco.adjusted(2, 2, -2, -2));
            p->drawLine(hueco.left() + 4, hueco.top() + 5, hueco.right() - 4, hueco.top() + 5);
            p->drawLine(hueco.left() + 7, hueco.top() + 2, hueco.left() + 7, hueco.bottom() - 2);
            p->restore();
        }
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const QSize s = QStyledItemDelegate::sizeHint(option, index);
        return QSize(s.width(), qMax(s.height(), kMiniatura + 6));
    }

private:
    QTreeWidget *m_tree = nullptr;
};

LayerDock::LayerDock(QWidget *parent)
    : QDockWidget(parent)
{
    setWindowTitle(QStringLiteral("Capas"));
    setObjectName(QStringLiteral("layerDock"));

    auto *container = new QWidget(this);
    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(4);
    setWidget(container);

    buildToolbar();

    m_tree = new QTreeWidget(container);
    m_tree->setColumnCount(3);
    m_tree->setHeaderHidden(true);
    // La indentación del árbol y sus flechas se quitan: se comerían el hueco del
    // ojo, y la profundidad la marca la flecha dibujada en la columna del nombre.
    m_tree->setRootIsDecorated(false);
    m_tree->setIndentation(0);
    m_tree->setIconSize(QSize(kMiniatura, kMiniatura));
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tree->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tree->setEditTriggers(QAbstractItemView::EditKeyPressed);
    m_tree->setUniformRowHeights(true);
    m_tree->setDragEnabled(true);
    m_tree->setAcceptDrops(true);
    m_tree->setDropIndicatorShown(true);
    m_tree->setDragDropMode(QAbstractItemView::InternalMove);
    m_tree->setDefaultDropAction(Qt::MoveAction);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Fixed);
    m_tree->header()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_tree->header()->setSectionResizeMode(2, QHeaderView::Stretch);
    // El mínimo de sección que impone el estilo son 38 px con Fusion, y se pasa
    // por encima de lo que se le pide: la columna del ojo medía lo que quería
    // ella, el hueco picable se calculaba con el ancho pedido y el ojo salía
    // gordo, corrido y con una franja muerta a su derecha.
    m_tree->header()->setMinimumSectionSize(kAnchoOjo);
    m_tree->setColumnWidth(0, kAnchoOjo);
    m_tree->setColumnWidth(1, kAnchoMiniatura);
    m_delegate = new LayerRowDelegate(m_tree, m_tree);
    m_tree->setItemDelegate(m_delegate);
    m_tree->viewport()->installEventFilter(this);
    layout->addWidget(m_tree, 1);

    buildControls();

    connect(m_addBtn, &QToolButton::clicked, this, &LayerDock::onAddLayer);
    connect(m_addFolderBtn, &QToolButton::clicked, this, &LayerDock::onAddFolder);
    connect(m_duplicateBtn, &QToolButton::clicked, this, &LayerDock::onDuplicate);
    connect(m_mergeBtn, &QToolButton::clicked, this, &LayerDock::onMergeDown);
    connect(m_upBtn, &QToolButton::clicked, this, &LayerDock::onMoveUp);
    connect(m_downBtn, &QToolButton::clicked, this, &LayerDock::onMoveDown);
    connect(m_removeBtn, &QToolButton::clicked, this, &LayerDock::onRemove);

    connect(m_opacitySlider, &QSlider::sliderPressed, this, &LayerDock::onOpacityPressed);
    connect(m_opacitySlider, &QSlider::valueChanged, this, &LayerDock::onOpacityChanged);
    connect(m_blendCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &LayerDock::onBlendChanged);

    connect(m_tree, &QTreeWidget::itemSelectionChanged, this, &LayerDock::onSelectionChanged);
    connect(m_tree, &QTreeWidget::itemChanged, this, &LayerDock::onItemChanged);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, &LayerDock::onItemDoubleClicked);
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, &LayerDock::showMenu);
}

void LayerDock::buildToolbar()
{
    auto *layout = qobject_cast<QVBoxLayout *>(widget()->layout());
    auto *fila = new QHBoxLayout();
    fila->setSpacing(2);

    m_addBtn = herramienta(Icons::layerAdd(), QStringLiteral("Añadir capa"));
    m_addFolderBtn = herramienta(Icons::folderAdd(), QStringLiteral("Nueva carpeta"));
    m_duplicateBtn = herramienta(Icons::layerDuplicate(), QStringLiteral("Duplicar"));
    m_mergeBtn = herramienta(Icons::mergeDown(), QStringLiteral("Fundir hacia abajo"));
    m_upBtn = herramienta(Icons::layerUp(), QStringLiteral("Subir"));
    m_downBtn = herramienta(Icons::layerDown(), QStringLiteral("Bajar"));
    m_removeBtn = herramienta(Icons::layerDelete(), QStringLiteral("Eliminar"));

    fila->addWidget(m_addBtn);
    fila->addWidget(m_addFolderBtn);
    fila->addWidget(m_duplicateBtn);
    fila->addWidget(m_mergeBtn);
    fila->addSpacing(6);
    fila->addWidget(m_upBtn);
    fila->addWidget(m_downBtn);
    fila->addSpacing(6);
    fila->addWidget(m_removeBtn);
    fila->addStretch(1);
    layout->addLayout(fila);
}

void LayerDock::buildControls()
{
    auto *layout = qobject_cast<QVBoxLayout *>(widget()->layout());

    auto *opFila = new QHBoxLayout();
    auto *opTexto = new QLabel(QStringLiteral("Opacidad"), this);
    m_opacitySlider = new QSlider(Qt::Horizontal, this);
    m_opacitySlider->setRange(0, 100);
    m_opacitySlider->setValue(100);
    m_opacityLabel = new QLabel(QStringLiteral("100%"), this);
    m_opacityLabel->setMinimumWidth(36);
    m_opacityLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    opFila->addWidget(opTexto);
    opFila->addWidget(m_opacitySlider, 1);
    opFila->addWidget(m_opacityLabel);
    layout->addLayout(opFila);

    auto *modoFila = new QHBoxLayout();
    auto *modoTexto = new QLabel(QStringLiteral("Modo"), this);
    m_blendCombo = new QComboBox(this);
    m_blendCombo->addItem(QStringLiteral("Normal"));
    m_blendCombo->addItem(QStringLiteral("Multiplicar"));
    m_blendCombo->addItem(QStringLiteral("Pantalla"));
    m_blendCombo->addItem(QStringLiteral("Añadir"));
    m_blendCombo->addItem(QStringLiteral("Restar"));
    m_blendCombo->addItem(QStringLiteral("Superponer"));
    modoFila->addWidget(modoTexto);
    modoFila->addWidget(m_blendCombo, 1);
    layout->addLayout(modoFila);
}

void LayerDock::setDocument(Document *document)
{
    if (document == m_document) {
        refresh();
        return;
    }
    m_document = document;
    // Las miniaturas van por identificador y cada documento empieza en el 1:
    // al cambiar de documento no sirve de nada lo que había guardado.
    m_miniaturas.clear();
    m_vistas.clear();
    m_expandidas.clear();
    m_hayExpansiones = false;
    refresh();
}

void LayerDock::applyTheme()
{
    // Los botones de la barra llevan el icono puesto desde que se montó el dock,
    // así que son lo único que no se entera solo del cambio de tema: sin
    // pedírselo otra vez quedan con la tinta de antes y en oscuro desaparecen.
    if (m_addBtn)
        m_addBtn->setIcon(Icons::layerAdd());
    if (m_addFolderBtn)
        m_addFolderBtn->setIcon(Icons::folderAdd());
    if (m_duplicateBtn)
        m_duplicateBtn->setIcon(Icons::layerDuplicate());
    if (m_mergeBtn)
        m_mergeBtn->setIcon(Icons::mergeDown());
    if (m_upBtn)
        m_upBtn->setIcon(Icons::layerUp());
    if (m_downBtn)
        m_downBtn->setIcon(Icons::layerDown());
    if (m_removeBtn)
        m_removeBtn->setIcon(Icons::layerDelete());
    // Y las miniaturas llevan el damero del color de fondo que había cuando se
    // hicieron; se tira la caché para que se rehagan con el de ahora.
    m_miniaturas.clear();
    m_vistas.clear();
    refresh();
}

QPixmap LayerDock::thumbnail(qint64 id, bool visible)
{
    if (!m_document || !m_tree)
        return QPixmap();

    const int index = m_document->layerIndexById(id);
    if (index < 0)
        return QPixmap();
    const Layer &layer = m_document->layers()[index];
    const Vista actual{layer.revision(),
                       layer.image().isNull() ? nullptr : layer.image().constBits()};

    const QString clave = QStringLiteral("%1:%2").arg(id).arg(visible ? 1 : 0);
    const auto guardada = m_miniaturas.constFind(clave);
    if (guardada != m_miniaturas.constEnd() && m_vistas.value(id).revision == actual.revision
        && m_vistas.value(id).buffer == actual.buffer)
        return guardada.value();

    // El damero, el marco y el icono de carpeta van por tema y no por la paleta
    // del árbol: al cambiar de tema la paleta todavía no ha bajado a los hijos
    // y la miniatura se cachea con los colores de antes.
    const bool claro = Icons::themeRef() != QLatin1String("dark");
    const bool carpeta = layer.isFolder();
    // El damero y el marco son para enmarcar píxeles; encima del icono de una
    // carpeta solo hacen ruido.
    QPixmap pm = carpeta ? QPixmap(kMiniatura, kMiniatura)
                         : damero(claro ? QColor(236, 236, 240) : QColor(80, 80, 86),
                                  claro ? QColor(210, 210, 218) : QColor(64, 64, 70));
    if (carpeta)
        pm.fill(Qt::transparent);
    QPainter p(&pm);
    if (carpeta) {
        Icons::folder().paint(&p, QRect(8, 8, kMiniatura - 16, kMiniatura - 16));
    } else if (!layer.image().isNull()) {
        const QImage mini = layer.image().scaled(kMiniatura, kMiniatura, Qt::KeepAspectRatio,
                                                 Qt::SmoothTransformation);
        p.drawImage((kMiniatura - mini.width()) / 2, (kMiniatura - mini.height()) / 2, mini);
    }
    if (!visible)
        p.fillRect(pm.rect(), QColor(0, 0, 0, 110));

    if (!carpeta) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(claro ? QColor(158, 158, 166) : QColor(92, 92, 98), 1));
        p.drawRect(0, 0, kMiniatura - 1, kMiniatura - 1);
    }
    p.end();

    m_miniaturas.insert(clave, pm);
    m_vistas.insert(id, actual);
    return pm;
}

void LayerDock::anidar(QTreeWidgetItem *bajo, qint64 padre, int profundidad)
{
    if (!m_document)
        return;
    m_profundidadMax = qMax(m_profundidadMax, profundidad);
    const QVector<Layer> &capas = m_document->layers();
    // El mazo se recorre de arriba abajo: la última entrada es la primera fila.
    for (int i = capas.size() - 1; i >= 0; --i) {
        const Layer &layer = capas[i];
        if (layer.parentId() != padre)
            continue;
        auto *item = bajo ? new QTreeWidgetItem(bajo) : new QTreeWidgetItem(m_tree);
        // Ni que ver DontShowIndicator: en Qt 6 no esconde la flechita, esconde
        // a los hijos enteros y la fila no se puede ni pulsar. Con la
        // indentación a cero no hay hueco para la flecha del árbol, así que la
        // política de siempre es la que vale.
        item->setChildIndicatorPolicy(QTreeWidgetItem::DontShowIndicatorWhenChildless);
        rellenar(item, i, profundidad);
        if (layer.isFolder()) {
            anidar(item, layer.id(), profundidad + 1);
            item->setExpanded(carpetaAbierta(layer.id()));
        }
    }
}

void LayerDock::rellenar(QTreeWidgetItem *item, int index, int profundidad)
{
    const Layer &layer = m_document->layers()[index];
    for (int columna = 0; columna < 3; ++columna) {
        item->setData(columna, IndexRole, index);
        item->setData(columna, IdRole, layer.id());
        item->setData(columna, LockedRole, layer.locked());
        item->setData(columna, AlphaLockedRole, layer.alphaLocked());
        item->setData(columna, ClippedRole, layer.clipped());
        item->setData(columna, TagRole, layer.tag());
        item->setData(columna, VisibleRole, layer.visible());
        item->setData(columna, FolderRole, layer.isFolder());
        item->setData(columna, DepthRole, profundidad);
    }
    item->setChildIndicatorPolicy(QTreeWidgetItem::DontShowIndicatorWhenChildless);
    item->setFlags(item->flags() | Qt::ItemIsEditable);
    item->setText(2, layer.name());
    item->setIcon(1, thumbnail(layer.id(), layer.visible()));
    item->setToolTip(0, QStringLiteral("Clic en el ojo para ocultar o mostrar"));

    QString info = layer.name();
    info += layer.isFolder() ? QStringLiteral("\nCarpeta") : QStringLiteral("\nCapa");
    if (!layer.visible())
        info += QStringLiteral(" · oculta");
    if (layer.locked())
        info += QStringLiteral(" · bloqueada");
    if (layer.alphaLocked())
        info += QStringLiteral(" · alfa bloqueado");
    if (layer.clipped())
        info += QStringLiteral(" · recorte a inferior");
    if (layer.isFolder() && layer.passThrough())
        info += QStringLiteral(" · paso directo");
    info += QStringLiteral(" · %1%").arg(qRound(layer.opacity() * 100));
    item->setToolTip(2, info);

    QFont fuente = item->font(2);
    fuente.setBold(index == m_document->activeLayerIndex());
    item->setFont(2, fuente);
    if (!layer.visible())
        item->setForeground(2, m_tree->palette().color(QPalette::PlaceholderText));
}

void LayerDock::volcar(QTreeWidgetItem *bajo, qint64 padre, QVector<Layer> &salida)
{
    const int n = bajo ? bajo->childCount() : m_tree->topLevelItemCount();
    // De la última fila a la primera: lo último que se ve es lo último del mazo.
    for (int i = n - 1; i >= 0; --i) {
        QTreeWidgetItem *item = bajo ? bajo->child(i) : m_tree->topLevelItem(i);
        const int index = item->data(0, IndexRole).toInt();
        if (index < 0 || index >= m_document->layers().size())
            continue;
        Layer copia = m_document->layers()[index];
        copia.setParentId(padre);
        salida.append(copia);
        if (copia.isFolder()) {
            volcar(item, copia.id(), salida);
        } else if (item->childCount() > 0) {
            // Al soltar encima de una capa de píxel Qt la convierte en nodo. Eso
            // en el documento no existe: los hijos salen justo detrás, en la
            // carpeta donde estaba la capa, y nadie pierde su dibujo.
            volcar(item, padre, salida);
        }
    }
}

void LayerDock::refresh()
{
    if (!m_tree)
        return;

    m_refreshing = true;
    const QSignalBlocker bloque(m_tree);

    // Se guarda cómo estaba cada carpeta y qué fila estaba seleccionada antes de
    // tirar el árbol: ocultar un trazo no debe cerrar lo que el autor abrió.
    const qint64 seleccion = currentIndex() >= 0
                                 ? m_document->layers()[currentIndex()].id()
                                 : 0;
    if (m_tree->topLevelItemCount() > 0) {
        m_expandidas.clear();
        for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
            QTreeWidgetItem *raiz = m_tree->topLevelItem(i);
            if (raiz->childCount() > 0 && raiz->isExpanded())
                m_expandidas.insert(raiz->data(0, IdRole).toLongLong());
            juntarExpandidas(raiz, m_expandidas);
        }
        m_hayExpansiones = true;
    }
    m_tree->clear();

    if (!m_document) {
        m_refreshing = false;
        updateUiState();
        return;
    }

    m_profundidadMax = 0;
    anidar(nullptr, 0, 0);
    // El hueco reservado en la columna de la miniatura es justo el del nivel más
    // hondo de la lista: sin carpetas la columna mide lo de siempre.
    m_tree->setColumnWidth(1, kAnchoMiniatura + sangrado(m_profundidadMax));

    qint64 objetivo = seleccion;
    if (objetivo == 0)
        objetivo = m_document->activeLayerIndex() >= 0
                       ? m_document->layers()[m_document->activeLayerIndex()].id()
                       : 0;
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it) {
        if ((*it)->data(0, IdRole).toLongLong() != objetivo)
            continue;
        m_tree->setCurrentItem(*it, 2);
        break;
    }

    // Poner la fila actual abre las carpetas que la tapan: si la selección está
    // dentro de una que el autor cerró, se reabriría en cada trazo. La expansión
    // guardada manda, así que se vuelve a aplicar después de seleccionar.
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
        if ((*it)->data(0, FolderRole).toBool())
            (*it)->setExpanded(carpetaAbierta((*it)->data(0, IdRole).toLongLong()));

    const Layer *capa = m_document->layerAt(currentIndex());
    const int porcentaje = qRound((capa ? capa->opacity() : 1.0) * 100);
    m_opacitySlider->setValue(porcentaje);
    m_opacityLabel->setText(QStringLiteral("%1%").arg(porcentaje));
    m_blendCombo->setCurrentIndex(capa ? int(capa->blendMode()) : 0);

    m_refreshing = false;
    updateUiState();
}

bool LayerDock::carpetaAbierta(qint64 id) const
{
    return !m_hayExpansiones || m_expandidas.contains(id);
}

void LayerDock::onContentChanged()
{
    // No se tira la caché: cada miniatura lleva la revisión y el buffer con los
    // que se hizo. Así un trazo cuesta una miniatura, no la lista entera.
    refresh();
}

void LayerDock::updateUiState()
{
    const int index = currentIndex();
    const Layer *capa = m_document ? m_document->layerAt(index) : nullptr;
    const bool esCarpeta = capa && capa->isFolder();

    if (m_addBtn)
        m_addBtn->setEnabled(m_document != nullptr);
    if (m_addFolderBtn)
        m_addFolderBtn->setEnabled(m_document != nullptr);
    if (m_duplicateBtn)
        m_duplicateBtn->setEnabled(capa != nullptr);
    if (m_mergeBtn)
        m_mergeBtn->setEnabled(capa && !esCarpeta && index > 0
                               && !m_document->layers()[index - 1].isFolder());
    if (m_upBtn)
        m_upBtn->setEnabled(capa && index < m_document->layers().size() - 1);
    if (m_downBtn)
        m_downBtn->setEnabled(capa && index > 0);
    if (m_removeBtn)
        m_removeBtn->setEnabled(capa && (esCarpeta || m_document->rasterLayerCount() > 1));
    if (m_opacitySlider)
        m_opacitySlider->setEnabled(capa != nullptr);
    if (m_blendCombo)
        m_blendCombo->setEnabled(capa != nullptr);
}

int LayerDock::currentIndex() const
{
    if (!m_tree || !m_document)
        return -1;
    QTreeWidgetItem *item = m_tree->currentItem();
    if (!item) {
        const QList<QTreeWidgetItem *> seleccion = m_tree->selectedItems();
        item = seleccion.isEmpty() ? nullptr : seleccion.first();
    }
    if (!item)
        return -1;
    const int index = item->data(0, IndexRole).toInt();
    if (index < 0 || index >= m_document->layers().size())
        return -1;
    return index;
}

void LayerDock::toggleVisibility(int index)
{
    if (!m_document)
        return;
    Layer *capa = m_document->layerAt(index);
    if (!capa)
        return;
    m_document->pushUndo();
    capa->setVisible(!capa->visible());
    refresh();
    emit documentChanged();
}

void LayerDock::setColorTag(int index, const QColor &color)
{
    if (!m_document)
        return;
    Layer *capa = m_document->layerAt(index);
    if (!capa || capa->tag() == color)
        return;
    m_document->pushUndo();
    capa->setTag(color);
    refresh();
}

bool LayerDock::eventFilter(QObject *obj, QEvent *event)
{
    if (!m_tree || obj != m_tree->viewport())
        return QDockWidget::eventFilter(obj, event);

    if (event->type() == QEvent::Drop) {
        // El reordenar lo hace Qt dentro del árbol; aquí nos enteramos después y
        // pasamos el orden nuevo al documento.
        QTimer::singleShot(0, this, &LayerDock::onRowsMoved);
        return QDockWidget::eventFilter(obj, event);
    }

    if (event->type() != QEvent::MouseButtonPress || !m_document)
        return QDockWidget::eventFilter(obj, event);

    auto *raton = static_cast<QMouseEvent *>(event);
    if (raton->button() != Qt::LeftButton)
        return QDockWidget::eventFilter(obj, event);

    const QPoint pos = raton->pos();
    QTreeWidgetItem *fila = m_tree->itemAt(pos);
    if (!fila)
        return QDockWidget::eventFilter(obj, event);

    // Ojo y flecha van en la pulsación y se quedan el evento: seleccionan nada,
    // que es lo que se espera de un clic en el ojo. El hueco de cada uno se toma
    // de la posición real de su columna, que es la misma que usa el delegate
    // para pintar: pedir los anchos por su cuenta es como se desalinearon una
    // vez. El ojo se lleva la columna entera.
    const int x = pos.x();
    if (x < m_tree->columnViewportPosition(1)) {
        toggleVisibility(fila->data(0, IndexRole).toInt());
        return true;
    }
    const int reserva = m_tree->columnWidth(1) - kAnchoMiniatura;
    const int izquierdaFlecha
        = m_tree->columnViewportPosition(2)
          + sangrado(fila->data(0, DepthRole).toInt()) - reserva;
    if (x >= izquierdaFlecha && x < izquierdaFlecha + kAnchoFlecha + 4
        && fila->childCount() > 0) {
        fila->setExpanded(!fila->isExpanded());
        m_tree->viewport()->update();
        return true;
    }
    return QDockWidget::eventFilter(obj, event);
}

void LayerDock::onAddLayer()
{
    if (!m_document)
        return;
    const int index = currentIndex();
    // La capa nueva entra en la carpeta de la fila seleccionada, o en la raíz.
    const qint64 padre = index >= 0 && !m_document->layers()[index].isFolder()
                             ? m_document->layers()[index].parentId()
                             : (index >= 0 ? m_document->layers()[index].id() : 0);
    m_document->addLayer(QStringLiteral("Capa %1").arg(m_document->rasterLayerCount() + 1),
                         padre);
    refresh();
    emit activeLayerChanged(m_document->activeLayerIndex());
    emit documentChanged();
}

void LayerDock::onAddFolder()
{
    if (!m_document)
        return;
    const int index = currentIndex();
    const qint64 padre = index >= 0 && !m_document->layers()[index].isFolder()
                             ? m_document->layers()[index].parentId()
                             : (index >= 0 ? m_document->layers()[index].id() : 0);
    m_document->addFolder(QStringLiteral("Carpeta %1").arg(m_document->layerCount() + 1), padre);
    refresh();
    emit documentChanged();
}

void LayerDock::onDuplicate()
{
    const int index = currentIndex();
    if (!m_document || index < 0)
        return;
    m_document->duplicateLayer(index);
    refresh();
    emit activeLayerChanged(m_document->activeLayerIndex());
    emit documentChanged();
}

void LayerDock::onMergeDown()
{
    const int index = currentIndex();
    if (!m_document || index < 0)
        return;
    m_document->mergeDown(index);
    refresh();
    emit activeLayerChanged(m_document->activeLayerIndex());
    emit documentChanged();
}

void LayerDock::onRemove()
{
    const int index = currentIndex();
    if (!m_document || index < 0)
        return;
    m_document->removeLayer(index);
    refresh();
    emit activeLayerChanged(m_document->activeLayerIndex());
    emit documentChanged();
}

void LayerDock::onMoveUp()
{
    const int index = currentIndex();
    if (!m_document || index < 0 || index >= m_document->layers().size() - 1)
        return;
    m_document->moveLayer(index, index + 1);
    refresh();
    emit activeLayerChanged(m_document->activeLayerIndex());
    emit documentChanged();
}

void LayerDock::onMoveDown()
{
    const int index = currentIndex();
    if (!m_document || index <= 0)
        return;
    m_document->moveLayer(index, index - 1);
    refresh();
    emit activeLayerChanged(m_document->activeLayerIndex());
    emit documentChanged();
}

void LayerDock::onOpacityPressed()
{
    // La foto de antes de arrastrar es la que hay que poder recuperar; si se
    // empujara en cada valueChanged el historial se llenaría de un solo gesto.
    if (m_document && !m_refreshing && currentIndex() >= 0)
        m_document->pushUndo();
}

void LayerDock::onOpacityChanged(int value)
{
    if (!m_document || m_refreshing)
        return;
    Layer *capa = m_document->layerAt(currentIndex());
    if (!capa)
        return;
    capa->setOpacity(value / 100.0);
    // La miniatura no cambia con la opacidad y el nombre tampoco: solo hace
    // falta el texto del porcentaje y repintar el lienzo.
    m_opacityLabel->setText(QStringLiteral("%1%").arg(value));
    emit documentChanged();
}

void LayerDock::onBlendChanged(int index)
{
    if (!m_document || m_refreshing)
        return;
    Layer *capa = m_document->layerAt(currentIndex());
    if (!capa)
        return;
    m_document->pushUndo();
    capa->setBlendMode(BlendMode(index));
    emit documentChanged();
}

void LayerDock::onSelectionChanged()
{
    if (m_refreshing || !m_document)
        return;
    const int index = currentIndex();
    if (index < 0) {
        updateUiState();
        return;
    }
    const Layer *capa = m_document->layerAt(index);
    const int porcentaje = qRound((capa ? capa->opacity() : 1.0) * 100);
    {
        const QSignalBlocker b(m_opacitySlider);
        m_opacitySlider->setValue(porcentaje);
    }
    m_opacityLabel->setText(QStringLiteral("%1%").arg(porcentaje));
    {
        const QSignalBlocker b(m_blendCombo);
        m_blendCombo->setCurrentIndex(capa ? int(capa->blendMode()) : 0);
    }
    if (index != m_document->activeLayerIndex()) {
        // Una carpeta no puede quedar activa: el documento tira de la primera
        // capa de píxel que tenga por debajo.
        m_document->setActiveLayer(index);
        emit activeLayerChanged(m_document->activeLayerIndex());
        for (QTreeWidgetItemIterator it(m_tree); *it; ++it) {
            const bool activa = (*it)->data(0, IndexRole).toInt()
                                == m_document->activeLayerIndex();
            QFont f = (*it)->font(2);
            if (f.bold() != activa) {
                f.setBold(activa);
                (*it)->setFont(2, f);
            }
        }
    }
    updateUiState();
}

void LayerDock::onItemChanged(QTreeWidgetItem *item, int column)
{
    if (!item || m_refreshing || !m_document || column != 2)
        return;
    Layer *capa = m_document->layerAt(item->data(0, IndexRole).toInt());
    if (!capa || capa->name() == item->text(2))
        return;
    capa->setName(item->text(2));
    // Reconstruir aquí mismo mataría la fila mientras el editor se está cerrando;
    // el tooltip lleva el nombre por delante y conviene que se entere.
    QTimer::singleShot(0, this, &LayerDock::refresh);
}

void LayerDock::onItemDoubleClicked(QTreeWidgetItem *item, int column)
{
    if (!item || !m_document || column != 2)
        return;
    m_tree->editItem(item, 2);
}

void LayerDock::onRowsMoved()
{
    if (m_refreshing || !m_document)
        return;
    QVector<Layer> orden;
    volcar(nullptr, 0, orden);
    if (orden.size() != m_document->layers().size())
        return;
    bool igual = true;
    for (int i = 0; i < orden.size(); ++i) {
        if (orden[i].id() != m_document->layers()[i].id()
            || orden[i].parentId() != m_document->layers()[i].parentId()) {
            igual = false;
            break;
        }
    }
    if (igual)
        return;

    m_document->applyLayerOrder(orden);
    refresh();
    emit activeLayerChanged(m_document->activeLayerIndex());
    emit documentChanged();
}

void LayerDock::showMenu(const QPoint &pos)
{
    if (!m_document)
        return;
    QTreeWidgetItem *item = m_tree->itemAt(pos);
    if (!item)
        return;
    const int index = item->data(0, IndexRole).toInt();
    const Layer *capa = m_document->layerAt(index);
    if (!capa)
        return;
    m_tree->setCurrentItem(item, 2);

    const bool esCarpeta = capa->isFolder();
    const qint64 miPadre = capa->parentId();
    // La carpeta que aparece justo encima en la lista: meter dentro es lo que se
    // espera al soltar una capa debajo de una carpeta y quedarse a medias.
    qint64 carpetaCercana = 0;
    for (int i = index - 1; i >= 0; --i) {
        if (m_document->layers()[i].isFolder()) {
            carpetaCercana = m_document->layers()[i].id();
            break;
        }
    }

    QMenu menu(this);
    QAction *renombrar = menu.addAction(QStringLiteral("Renombrar"));
    connect(renombrar, &QAction::triggered, this, [this, item] { m_tree->editItem(item, 2); });

    QAction *visibilidad = menu.addAction(capa->visible() ? QStringLiteral("Ocultar")
                                                           : QStringLiteral("Mostrar"));
    connect(visibilidad, &QAction::triggered, this, [this, index] { toggleVisibility(index); });

    QAction *bloquear = menu.addAction(capa->locked() ? QStringLiteral("Desbloquear")
                                                      : QStringLiteral("Bloquear"));
    connect(bloquear, &QAction::triggered, this, [this, index] {
        Layer *l = m_document->layerAt(index);
        if (!l)
            return;
        m_document->pushUndo();
        l->setLocked(!l->locked());
        refresh();
        emit documentChanged();
    });

    QAction *bloquearAlfa = menu.addAction(capa->alphaLocked()
                                               ? QStringLiteral("Desbloquear alfa")
                                               : QStringLiteral("Bloquear alfa"));
    connect(bloquearAlfa, &QAction::triggered, this, [this, index] {
        Layer *l = m_document->layerAt(index);
        if (!l)
            return;
        m_document->pushUndo();
        l->setAlphaLocked(!l->alphaLocked());
        refresh();
        emit documentChanged();
    });

    QAction *recortar = menu.addAction(capa->clipped()
                                           ? QStringLiteral("Quitar recorte a inferior")
                                           : QStringLiteral("Recortar a capa inferior"));
    recortar->setEnabled(!esCarpeta && index > 0 && !m_document->layers()[index - 1].isFolder());
    connect(recortar, &QAction::triggered, this, [this, index] {
        Layer *l = m_document->layerAt(index);
        if (!l)
            return;
        m_document->pushUndo();
        l->setClipped(!l->clipped());
        refresh();
        emit documentChanged();
    });

    QMenu *colores = menu.addMenu(QStringLiteral("Color"));
    QAction *sinColor = colores->addAction(QStringLiteral("Sin color"));
    connect(sinColor, &QAction::triggered, this, [this, index] { setColorTag(index, QColor()); });
    colores->addSeparator();
    for (const Etiqueta &etiqueta : kEtiquetas) {
        QPixmap muestra(16, 16);
        muestra.fill(etiqueta.color);
        QAction *accion = colores->addAction(QIcon(muestra), QString::fromUtf8(etiqueta.nombre));
        const QColor color = etiqueta.color;
        connect(accion, &QAction::triggered, this, [this, index, color] {
            setColorTag(index, color);
        });
    }

    menu.addSeparator();
    QAction *duplicar = menu.addAction(QStringLiteral("Duplicar"));
    connect(duplicar, &QAction::triggered, this, &LayerDock::onDuplicate);
    QAction *fundir = menu.addAction(QStringLiteral("Fundir hacia abajo"));
    fundir->setEnabled(!esCarpeta && index > 0
                       && !m_document->layers()[index - 1].isFolder());
    connect(fundir, &QAction::triggered, this, &LayerDock::onMergeDown);
    QAction *subir = menu.addAction(QStringLiteral("Subir"));
    subir->setEnabled(index < m_document->layers().size() - 1);
    connect(subir, &QAction::triggered, this, &LayerDock::onMoveUp);
    QAction *bajar = menu.addAction(QStringLiteral("Bajar"));
    bajar->setEnabled(index > 0);
    connect(bajar, &QAction::triggered, this, &LayerDock::onMoveDown);

    menu.addSeparator();
    QAction *meter = menu.addAction(QStringLiteral("Meter en la carpeta de encima"));
    meter->setEnabled(!esCarpeta && carpetaCercana != 0 && carpetaCercana != miPadre);
    connect(meter, &QAction::triggered, this, [this, index, carpetaCercana] {
        m_document->setLayerParent(index, carpetaCercana);
        refresh();
        emit documentChanged();
    });
    QAction *sacar = menu.addAction(QStringLiteral("Sacar de la carpeta"));
    sacar->setEnabled(miPadre != 0);
    connect(sacar, &QAction::triggered, this, [this, index] {
        m_document->setLayerParent(index, 0);
        refresh();
        emit documentChanged();
    });

    QAction *dentro = menu.addAction(esCarpeta ? QStringLiteral("Añadir capa dentro")
                                               : QStringLiteral("Añadir capa"));
    connect(dentro, &QAction::triggered, this, &LayerDock::onAddLayer);
    QAction *subcarpeta = menu.addAction(esCarpeta ? QStringLiteral("Añadir subcarpeta")
                                                   : QStringLiteral("Nueva carpeta"));
    connect(subcarpeta, &QAction::triggered, this, &LayerDock::onAddFolder);

    QAction *aislar = menu.addAction(QStringLiteral("Aislar (ocultar las demás)"));
    connect(aislar, &QAction::triggered, this, [this, index] {
        const qint64 miPadreActual = m_document->layers()[index].parentId();
        const int fin = m_document->blockEnd(index);
        m_document->pushUndo();
        for (int i = 0; i < m_document->layers().size(); ++i) {
            bool dentro = i >= index && i < fin;
            for (qint64 anc = miPadreActual; anc != 0 && !dentro;) {
                const int ai = m_document->layerIndexById(anc);
                if (ai < 0)
                    break;
                if (ai == i)
                    dentro = true;
                anc = m_document->layers()[ai].parentId();
            }
            m_document->mutableLayer(i).setVisible(dentro);
        }
        refresh();
        emit documentChanged();
    });

    QAction *borrar = menu.addAction(esCarpeta ? QStringLiteral("Eliminar carpeta")
                                               : QStringLiteral("Eliminar capa"));
    borrar->setEnabled(esCarpeta || m_document->rasterLayerCount() > 1);
    connect(borrar, &QAction::triggered, this, &LayerDock::onRemove);

    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}

} // namespace nsp
