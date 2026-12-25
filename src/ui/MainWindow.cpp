#include "ui/MainWindow.h"

#include "canvas/CanvasWidget.h"
#include "core/BrushSettings.h"
#include "core/Document.h"
#include "io/ClipReader.h"
#include "io/GifReader.h"
#include "io/GifWriter.h"
#include "io/KraReader.h"
#include "io/ProjectIO.h"
#include "io/VideoExporter.h"
#include "tools/BrushTool.h"
#include "tools/CloneStampTool.h"
#include "tools/EraserTool.h"
#include "tools/EyedropperTool.h"
#include "tools/FillTool.h"
#include "tools/GradientTool.h"
#include "tools/HandTool.h"
#include "tools/LassoTool.h"
#include "tools/LiquifyTool.h"
#include "tools/MagicWandTool.h"
#include "tools/MoveTool.h"
#include "tools/TextTool.h"
#include "tools/PenTool.h"
#include "tools/SelectTool.h"
#include "tools/SmudgeTool.h"
#include "tools/ToolManager.h"
#include "tools/ZoomTool.h"
#include "ui/BrushOptionsBar.h"
#include "ui/AnimationDock.h"
#include "ui/CarbonPaperOverlay.h"
#include "ui/ColorDock.h"
#include "ui/GuideDock.h"
#include "ui/Icons.h"
#include "ui/LayerDock.h"
#include "ui/MagicWandDock.h"
#include "ui/NewDocumentDialog.h"
#include "ui/PreferencesDialog.h"
#include "ui/RadialMenu.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QDateTime>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QImage>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPalette>
#include <QProgressDialog>
#include <QScrollArea>
#include <QSettings>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyleFactory>
#include <QToolBar>
#include <QToolButton>

namespace nsp {

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("NaixStudioPaint"));
    setObjectName(QStringLiteral("naixStudioPaintWindow"));
    resize(1360, 860);

    // Motor de herramientas.
    m_toolManager = new ToolManager;
    m_toolManager->registerTool(ToolManager::ToolId::Brush, new BrushTool);
    m_toolManager->registerTool(ToolManager::ToolId::Eraser, new EraserTool);
    m_toolManager->registerTool(ToolManager::ToolId::Fill, new FillTool);
    m_toolManager->registerTool(ToolManager::ToolId::Select, new SelectTool);
    m_toolManager->registerTool(ToolManager::ToolId::Eyedropper, new EyedropperTool);
    m_toolManager->registerTool(ToolManager::ToolId::Hand, new HandTool);
    m_toolManager->registerTool(ToolManager::ToolId::Zoom, new ZoomTool);
    m_toolManager->registerTool(ToolManager::ToolId::Gradient, new GradientTool);
    m_toolManager->registerTool(ToolManager::ToolId::MagicWand, new MagicWandTool);
    m_toolManager->registerTool(ToolManager::ToolId::Smudge, new SmudgeTool);
    m_toolManager->registerTool(ToolManager::ToolId::Lasso, new LassoTool);
    m_toolManager->registerTool(ToolManager::ToolId::Liquify, new LiquifyTool);
    m_toolManager->registerTool(ToolManager::ToolId::Pen, new PenTool);
    m_toolManager->registerTool(ToolManager::ToolId::CloneStamp, new CloneStampTool);
    m_toolManager->registerTool(ToolManager::ToolId::Move, new MoveTool);
    m_toolManager->registerTool(ToolManager::ToolId::Text, new TextTool);

    // Documento y lienzo.
    m_document = new Document(1920, 1080);
    m_canvas = new CanvasWidget(this);
    m_canvas->setDocument(m_document);
    m_canvas->setToolManager(m_toolManager);
    setCentralWidget(m_canvas);

    m_radialMenu = new RadialMenu(this);

    createActions();
    createMenus();
    createToolBar();
    createDocks();
    createWindowMenu();
    createStatusBar();
    connectColorToBrush();
    updateTitle();
    m_canvas->setFocus();

    connect(m_canvas, &CanvasWidget::contextMenuRequested, this, &MainWindow::showRadialMenu);
    connect(m_canvas, &CanvasWidget::zoomChanged, this, &MainWindow::updateZoomLabel);
    connect(m_canvas, &CanvasWidget::filesDropped, this, [this](const QStringList &paths) {
        for (const QString &path : paths) {
            if (KraReader::isKraPath(path) || GifReader::isGifPath(path))
                openFile(path);   // un .kra o un .gif reemplazan el documento (con aviso)
            else
                importImageFromPath(path);
        }
    });

    // Al cambiar de herramienta se confirma cualquier selección flotante
    // y se muestra/oculta el dock de la varita mágica.
    connect(m_toolManager, &ToolManager::toolChanged, this, [this]() {
        if (m_document && m_document->hasFloatingSelection()) {
            m_document->commitFloating();
            m_canvas->notifyDocumentChanged();
        }
        // Mostrar dock de varita solo cuando la varita está activa.
        const bool isWand = m_toolManager->currentToolId() == ToolManager::ToolId::MagicWand;
        if (isWand) {
            m_magicWandDock->setTool(
                static_cast<MagicWandTool *>(m_toolManager->currentTool()));
            m_magicWandDock->show();
            m_magicWandDock->raise();
        } else {
            m_magicWandDock->hide();
        }
    });

    applyTheme(PreferencesDialog::theme());

    // El diseño sobrevive al reinicio: qué docks están abiertos y dónde. Vale
    // sobre todo para la línea de tiempo, que quien anima la quiere siempre
    // puesta y no quiere volver a colocarla cada vez que abre el programa.
    QSettings ajustes;
    restoreState(ajustes.value(QStringLiteral("ui/state")).toByteArray());
}

MainWindow::~MainWindow()
{
    delete m_toolManager;
    delete m_document;
}

void MainWindow::createActions()
{
    auto add = [this](const QString &text, void (MainWindow::*slot)(),
                      const QKeySequence &key, const QString &tip, const QIcon &icon = QIcon()) {
        QAction *action = new QAction(icon, text, this);
        action->setShortcut(key);
        action->setStatusTip(tip);
        action->setToolTip(tip);
        connect(action, &QAction::triggered, this, slot);
        // Registrar el atajo en la ventana: así funciona incluso en modo
        // Clean & Focus, donde la barra de menú (dueña de los atajos de las
        // acciones del menú) está oculta.
        addAction(action);
        return action;
    };

    m_actions.newDoc = add(QStringLiteral("&Nuevo…"), &MainWindow::onNewDocument, QKeySequence::New,
                           QStringLiteral("Crear un documento nuevo (elige el tamaño)"));
    m_actions.open = add(QStringLiteral("&Abrir…"), &MainWindow::onOpenDocument, QKeySequence::Open,
                         QStringLiteral("Abrir un proyecto .nsp"));
    m_actions.importImage = add(QStringLiteral("Importar imagen…"), &MainWindow::onImportImage,
                                QKeySequence(QStringLiteral("Ctrl+Shift+I")),
                                QStringLiteral("Importar imagen como nueva capa"));
    m_actions.save = add(QStringLiteral("&Guardar"), &MainWindow::onSaveDocument, QKeySequence::Save,
                         QStringLiteral("Guardar el proyecto"));
    m_actions.saveAs = add(QStringLiteral("Guardar &como…"), &MainWindow::onSaveDocumentAs,
                           QKeySequence::SaveAs, QStringLiteral("Guardar el proyecto en otro archivo"));
    m_actions.exportPng = add(QStringLiteral("Exportar región PNG…"), &MainWindow::onExportRegion,
                              QKeySequence(QStringLiteral("Ctrl+E")),
                              QStringLiteral("Exportar la selección (o todo el contenido) a PNG"),
                              Icons::exportPng());
    m_actions.exportAll = add(QStringLiteral("Exportar lienzo completo PNG…"),
                              &MainWindow::onExportAll,
                              QKeySequence(QStringLiteral("Ctrl+Shift+E")),
                              QStringLiteral("Exportar el canvas entero a PNG"),
                              Icons::exportPng());
    m_actions.quit = add(QStringLiteral("&Salir"), &MainWindow::onQuit, QKeySequence::Quit,
                         QStringLiteral("Salir de la aplicación"));

    m_actions.undo = add(QStringLiteral("&Deshacer"), &MainWindow::onUndo, QKeySequence::Undo,
                         QStringLiteral("Deshacer la última acción"));
    m_actions.redo = add(QStringLiteral("&Rehacer"), &MainWindow::onRedo, QKeySequence::Redo,
                         QStringLiteral("Rehacer la última acción deshecha"));

    // Animación. La coma y el punto son los que usan los de siempre para ir de
    // fotograma en fotograma; Espacio está pillado por el paneo del lienzo, así
    // que reproducir va con Alt.
    m_actions.frameFirst = add(QStringLiteral("Primer fotograma"), &MainWindow::onFrameFirst,
                               QKeySequence(),
                               QStringLiteral("Ir al primer fotograma"));
    m_actions.framePrev = add(QStringLiteral("Fotograma &anterior"), &MainWindow::onFramePrevious,
                              QKeySequence(QStringLiteral(",")),
                              QStringLiteral("Fotograma anterior (,)"));
    m_actions.framePlay = add(QStringLiteral("&Reproducir"), &MainWindow::onTogglePlay,
                              QKeySequence(QStringLiteral("Alt+P")),
                              QStringLiteral("Reproducir la animación en bucle (Alt+P)"),
                              Icons::play());
    m_actions.frameNext = add(QStringLiteral("Fotograma &siguiente"), &MainWindow::onFrameNext,
                              QKeySequence(QStringLiteral(".")),
                              QStringLiteral("Fotograma siguiente (.)"));
    m_actions.frameLast = add(QStringLiteral("Último fotograma"), &MainWindow::onFrameLast,
                              QKeySequence(),
                              QStringLiteral("Ir al último fotograma"));
    m_actions.frameAdd = add(QStringLiteral("&Nuevo fotograma"), &MainWindow::onAddFrame,
                             QKeySequence(QStringLiteral("Ctrl+Shift+N")),
                             QStringLiteral("Añadir un fotograma con el mazo copiado"),
                             Icons::frameAdd());
    m_actions.frameDuplicate = add(QStringLiteral("&Duplicar fotograma"),
                                   &MainWindow::onDuplicateFrame, QKeySequence(),
                                   QStringLiteral("Duplicar el fotograma actual"),
                                   Icons::frameDuplicate());
    m_actions.frameClear = add(QStringLiteral("&Vaciar fotograma"), &MainWindow::onClearFrame,
                               QKeySequence(),
                               QStringLiteral("Dejar el fotograma actual en blanco, conservando sus capas"),
                               Icons::frameClear());
    m_actions.frameRemove = add(QStringLiteral("&Eliminar fotograma"), &MainWindow::onRemoveFrame,
                                 QKeySequence(),
                                 QStringLiteral("Quitar el fotograma actual"),
                                 Icons::frameDelete());

    // Exportar la animación. Las tres salidas salen de los fotogramas por
    // índice, uno por archivo: quien quiera las exposiciones expandidas se
    // duplica el fotograma. Se avisa, porque no es lo que hace Krita.
    m_actions.exportFrames = add(QStringLiteral("Secuencia de &PNG…"),
                                 &MainWindow::onExportFrameSequence, QKeySequence(),
                                 QStringLiteral("Escribir un PNG por fotograma en una carpeta"),
                                 Icons::exportPng());
    m_actions.exportGif = add(QStringLiteral("&GIF animado…"), &MainWindow::onExportGif,
                              QKeySequence(),
                              QStringLiteral("Grabar la animación en un GIF, con las exposiciones y en bucle"),
                              Icons::exportGif());
    m_actions.exportVideo = add(QStringLiteral("Vídeo &MP4…"), &MainWindow::onExportVideo,
                                QKeySequence(),
                                QStringLiteral("Grabar la animación en MP4 con ffmpeg"),
                                Icons::exportVideo());
    // Mejor la entrada apagada que un aviso al pincharla; el diálogo de
    // preferencias la vuelve a encender cuando se le pone la ruta.
    m_actions.exportVideo->setEnabled(VideoExporter::isAvailable());

    m_actions.resizeCanvas = add(QStringLiteral("Cambiar tamaño del lienzo…"),
                                 &MainWindow::onResizeCanvas,
                                 QKeySequence(QStringLiteral("Ctrl+Alt+R")),
                                 QStringLiteral("Redimensionar el lienzo conservando el contenido"));

    m_actions.carbonPaper = add(QStringLiteral("Papel carbón…"),
                                &MainWindow::onCarbonPaper, QKeySequence(),
                                QStringLiteral("Hoja de calco translúcida sobre el lienzo para calcar dibujos"),
                                Icons::paper());
    m_actions.carbonLock = add(QStringLiteral("Paso de clics del papel carbón"),
                               &MainWindow::onToggleCarbonPassThrough,
                               QKeySequence(QStringLiteral("Ctrl+Shift+T")),
                               QStringLiteral("Bloquea el ratón del papel carbón y dibuja por detrás"),
                               Icons::lock());
    m_actions.carbonLock->setCheckable(true);

    m_actions.brush = add(QStringLiteral("Pincel"), &MainWindow::onSetBrushTool,
                          QKeySequence(QStringLiteral("B")), QStringLiteral("Pincel (B)"),
                          Icons::brush());
    m_actions.eraser = add(QStringLiteral("Goma"), &MainWindow::onSetEraserTool,
                           QKeySequence(QStringLiteral("E")), QStringLiteral("Goma (E)"),
                           Icons::eraser());
    m_actions.fill = add(QStringLiteral("Relleno"), &MainWindow::onSetFillTool,
                         QKeySequence(QStringLiteral("G")), QStringLiteral("Relleno (G)"),
                         Icons::fill());
    m_actions.select = add(QStringLiteral("Selección"), &MainWindow::onSetSelectTool,
                           QKeySequence(QStringLiteral("M")),
                           QStringLiteral("Selección (M) — esquinas escalan, Shift+esquina deforma"),
                           Icons::select());

    m_actions.eyedropper = add(QStringLiteral("Cuentagotas"), &MainWindow::onSetEyedropperTool,
                               QKeySequence(QStringLiteral("I")),
                               QStringLiteral("Cuentagotas (I) — Alt: muestra de la capa activa"),
                               Icons::eyedropper());
    m_actions.hand = add(QStringLiteral("Mano"), &MainWindow::onSetHandTool,
                         QKeySequence(QStringLiteral("H")),
                         QStringLiteral("Mano (H) — arrastrar o Espacio para desplazarse"),
                         Icons::hand());
    m_actions.zoomTool = add(QStringLiteral("Zoom"), &MainWindow::onSetZoomTool,
                             QKeySequence(QStringLiteral("Z")),
                             QStringLiteral("Zoom (Z) — arrastrar arriba/derecha acerca"),
                             Icons::zoomTool());
    m_actions.gradient = add(QStringLiteral("Degradado"), &MainWindow::onSetGradientTool,
                             QKeySequence(QStringLiteral("U")),
                             QStringLiteral("Degradado (U) — Shift: radial"),
                             Icons::gradient());
    m_actions.magicWand = add(QStringLiteral("Varita mágica"), &MainWindow::onSetMagicWandTool,
                              QKeySequence(QStringLiteral("W")),
                              QStringLiteral("Varita mágica (W) — Shift suma, Alt resta"),
                              Icons::magicWand());
    m_actions.smudge = add(QStringLiteral("Dedo (Smudge)"), &MainWindow::onSetSmudgeTool,
                           QKeySequence(QStringLiteral("S")),
                           QStringLiteral("Dedo (S) — emborronar pintura"),
                           Icons::smudge());
    m_actions.lasso = add(QStringLiteral("Lazo"), &MainWindow::onSetLassoTool,
                          QKeySequence(QStringLiteral("L")),
                          QStringLiteral("Lazo (L) — libre o poligonal (Enter cierra)"),
                          Icons::lasso());
    m_actions.liquify = add(QStringLiteral("Liquify"), &MainWindow::onSetLiquifyTool,
                            QKeySequence(QStringLiteral("K")),
                            QStringLiteral("Liquify (K) — Alt: infla, Ctrl: pellizca"),
                            Icons::liquify());
    m_actions.pen = add(QStringLiteral("Pluma"), &MainWindow::onSetPenTool,
                        QKeySequence(QStringLiteral("P")),
                        QStringLiteral("Pluma (P) — un punto por clic, Enter pinta"),
                        Icons::pen());
    m_actions.cloneStamp = add(QStringLiteral("Clonar"), &MainWindow::onSetCloneStampTool,
                               QKeySequence(QStringLiteral("C")),
                               QStringLiteral("Clonar (C) — Alt+clic: origen"),
                               Icons::cloneStamp());
    m_actions.moveTool = add(QStringLiteral("Mover"), &MainWindow::onSetMoveTool,
                             QKeySequence(QStringLiteral("V")),
                             QStringLiteral("Mover (V) — arrastrar la capa activa"),
                             Icons::move());
    m_actions.textTool = add(QStringLiteral("Texto"), &MainWindow::onSetTextTool,
                             QKeySequence(QStringLiteral("T")),
                             QStringLiteral("Texto (T) — insertar texto en la capa activa"),
                             Icons::text());

    // Atajos del lienzo para la herramienta activa (Enter cierra lazo/pluma).
    // Solo se disparan cuando el foco está en el lienzo, para no interferir
    // con la escritura en campos.
    auto canvasShortcut = [this](const QKeySequence &seq, int key,
                                 Qt::KeyboardModifiers modifiers) {
        QAction *action = new QAction(this);
        action->setShortcut(seq);
        action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        m_canvas->addAction(action);
        connect(action, &QAction::triggered, this,
                [this, key, modifiers]() { onCanvasKeyCommand(key, modifiers); });
        return action;
    };
    canvasShortcut(QKeySequence(QStringLiteral("Return")), Qt::Key_Return, Qt::NoModifier);
    canvasShortcut(QKeySequence(QStringLiteral("Enter")), Qt::Key_Enter, Qt::NoModifier);
    canvasShortcut(QKeySequence(Qt::Key_Escape), Qt::Key_Escape, Qt::NoModifier);

    m_actions.zoomFit = add(QStringLiteral("Ajustar a pantalla"), &MainWindow::onSetZoomToFit,
                            QKeySequence(QStringLiteral("Ctrl+0")),
                            QStringLiteral("Ajustar el zoom a la ventana"), Icons::zoomFit());
    m_actions.zoomActual = add(QStringLiteral("Tamaño real"), &MainWindow::onSetZoomActual,
                               QKeySequence(QStringLiteral("Ctrl+1")),
                               QStringLiteral("Zoom al 100%"), Icons::zoomActual());

    m_actions.focusMode = add(QStringLiteral("Modo Clean & Focus"), &MainWindow::onToggleFocusMode,
                              QKeySequence(Qt::Key_Tab),
                              QStringLiteral("Ocultar/mostrar toda la interfaz (Tab)"));

    // Sin atajo propio: el Esc lo lleva el lienzo a la herramienta activa, y
    // su caída, cuando nadie lo consume, es limpiar la selección. Poner aquí el
    // mismo Esc dejaba los dos sin disparar, por ambiguos.
    m_actions.clearSelection = add(QStringLiteral("Quitar selección"), &MainWindow::onClearSelection,
                                   QKeySequence(), QStringLiteral("Limpiar la selección actual"));

    m_actions.invertSelection = add(QStringLiteral("Invertir selección"),
                                    &MainWindow::onInvertSelection,
                                    QKeySequence(QStringLiteral("Ctrl+Shift+I")),
                                    QStringLiteral("Invertir la selección sobre todo el canvas"));
    m_actions.deleteContent = add(QStringLiteral("Eliminar contenido de la selección"),
                                  &MainWindow::onDeleteSelectionContent, QKeySequence::Delete,
                                  QStringLiteral("Borrar los píxeles dentro de la selección (Supr)"));
    m_actions.copySelection = add(QStringLiteral("&Copiar selección"), &MainWindow::onCopySelection,
                                  QKeySequence::Copy,
                                  QStringLiteral("Copiar el contenido de la selección"));
    m_actions.pasteLayer = add(QStringLiteral("&Pegar como nueva capa"), &MainWindow::onPasteAsLayer,
                               QKeySequence::Paste,
                               QStringLiteral("Pegar el portapapeles en una capa nueva (Ctrl+V)"));

    m_actions.preferences = add(QStringLiteral("&Preferencias…"), &MainWindow::onShowPreferences,
                                QKeySequence(QStringLiteral("Ctrl+,")),
                                QStringLiteral("Ajustes de la aplicación (motor de render, etc.)"));
}

void MainWindow::createMenus()
{
    QMenu *fileMenu = menuBar()->addMenu(QStringLiteral("&Archivo"));
    fileMenu->addAction(m_actions.newDoc);
    fileMenu->addAction(m_actions.open);
    m_recentFilesMenu = fileMenu->addMenu(QStringLiteral("Abrir recientes"));
    rebuildRecentFilesMenu();
    fileMenu->addAction(m_actions.importImage);
    fileMenu->addSeparator();
    fileMenu->addAction(m_actions.save);
    fileMenu->addAction(m_actions.saveAs);
    fileMenu->addSeparator();
    fileMenu->addAction(m_actions.exportPng);
    fileMenu->addAction(m_actions.exportAll);
    fileMenu->addSeparator();
    fileMenu->addAction(m_actions.quit);

    QMenu *editMenu = menuBar()->addMenu(QStringLiteral("&Edición"));
    editMenu->addAction(m_actions.undo);
    editMenu->addAction(m_actions.redo);
    editMenu->addSeparator();
    editMenu->addAction(m_actions.copySelection);
    editMenu->addAction(m_actions.pasteLayer);
    editMenu->addAction(m_actions.deleteContent);

    QMenu *toolsMenu = menuBar()->addMenu(QStringLiteral("&Herramientas"));
    toolsMenu->addAction(m_actions.brush);
    toolsMenu->addAction(m_actions.eraser);
    toolsMenu->addAction(m_actions.fill);
    toolsMenu->addSeparator();
    toolsMenu->addAction(m_actions.select);
    toolsMenu->addAction(m_actions.magicWand);
    toolsMenu->addAction(m_actions.lasso);
    toolsMenu->addAction(m_actions.eyedropper);
    toolsMenu->addSeparator();
    toolsMenu->addAction(m_actions.gradient);
    toolsMenu->addAction(m_actions.smudge);
    toolsMenu->addAction(m_actions.liquify);
    toolsMenu->addAction(m_actions.pen);
    toolsMenu->addAction(m_actions.cloneStamp);
    toolsMenu->addAction(m_actions.moveTool);
    toolsMenu->addAction(m_actions.textTool);
    toolsMenu->addSeparator();
    toolsMenu->addAction(m_actions.hand);
    toolsMenu->addAction(m_actions.zoomTool);

    QMenu *selMenu = menuBar()->addMenu(QStringLiteral("&Selección"));
    selMenu->addAction(m_actions.select);
    selMenu->addSeparator();
    selMenu->addAction(m_actions.invertSelection);
    selMenu->addAction(m_actions.copySelection);
    selMenu->addAction(m_actions.pasteLayer);
    selMenu->addAction(m_actions.deleteContent);
    selMenu->addSeparator();
    selMenu->addAction(m_actions.clearSelection);

    QMenu *viewMenu = menuBar()->addMenu(QStringLiteral("&Ver"));
    viewMenu->addAction(m_actions.zoomFit);
    viewMenu->addAction(m_actions.zoomActual);
    viewMenu->addSeparator();
    viewMenu->addAction(m_actions.focusMode);

    QMenu *animMenu = menuBar()->addMenu(QStringLiteral("&Animación"));
    animMenu->addAction(m_actions.framePrev);
    animMenu->addAction(m_actions.frameNext);
    animMenu->addAction(m_actions.frameFirst);
    animMenu->addAction(m_actions.frameLast);
    animMenu->addSeparator();
    animMenu->addAction(m_actions.framePlay);
    animMenu->addSeparator();
    animMenu->addAction(m_actions.frameAdd);
    animMenu->addAction(m_actions.frameDuplicate);
    animMenu->addAction(m_actions.frameClear);
    animMenu->addAction(m_actions.frameRemove);
    animMenu->addSeparator();
    animMenu->addAction(m_actions.exportFrames);
    animMenu->addAction(m_actions.exportGif);
    animMenu->addAction(m_actions.exportVideo);

    QMenu *settingsMenu = menuBar()->addMenu(QStringLiteral("&Ajustes"));
    settingsMenu->addAction(m_actions.preferences);

    QMenu *canvasMenu = menuBar()->addMenu(QStringLiteral("&Canvas"));
    canvasMenu->addAction(m_actions.resizeCanvas);
    canvasMenu->addSeparator();
    canvasMenu->addAction(m_actions.carbonPaper);
    canvasMenu->addAction(m_actions.carbonLock);
}

void MainWindow::createToolBar()
{
    // Barra izquierda: herramientas.
    QToolBar *toolsBar = addToolBar(QStringLiteral("Herramientas"));
    toolsBar->setObjectName(QStringLiteral("toolsToolBar"));
    toolsBar->setMovable(false);
    toolsBar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    addToolBar(Qt::LeftToolBarArea, toolsBar);
    toolsBar->addAction(m_actions.brush);
    toolsBar->addAction(m_actions.eraser);
    toolsBar->addAction(m_actions.fill);
    toolsBar->addAction(m_actions.select);
    toolsBar->addSeparator();
    toolsBar->addAction(m_actions.magicWand);
    toolsBar->addAction(m_actions.lasso);
    toolsBar->addAction(m_actions.eyedropper);
    toolsBar->addSeparator();
    toolsBar->addAction(m_actions.gradient);
    toolsBar->addAction(m_actions.smudge);
    toolsBar->addAction(m_actions.liquify);
    toolsBar->addAction(m_actions.pen);
    toolsBar->addAction(m_actions.cloneStamp);
    toolsBar->addAction(m_actions.moveTool);
    toolsBar->addAction(m_actions.textTool);
    toolsBar->addSeparator();
    toolsBar->addAction(m_actions.hand);
    toolsBar->addAction(m_actions.zoomTool);

    // Barra superior: zoom + opciones de pincel.
    QToolBar *topBar = addToolBar(QStringLiteral("Zoom y pincel"));
    topBar->setObjectName(QStringLiteral("zoomToolBar"));
    topBar->setMovable(false);
    topBar->addAction(m_actions.zoomFit);
    topBar->addAction(m_actions.zoomActual);
    topBar->addSeparator();
    m_brushBar = new BrushOptionsBar(this);
    m_brushBar->setToolManager(m_toolManager);
    topBar->addWidget(m_brushBar);
}

void MainWindow::createDocks()
{
    // Contenido con scroll: si el dock queda pequeño (flotante o acoplado),
    // los controles se desplazan en vez de recortarse o pisarse.
    auto makeScrollable = [](QDockWidget *dock) {
        QScrollArea *area = new QScrollArea(dock);
        area->setWidgetResizable(true);
        area->setFrameShape(QFrame::NoFrame);
        area->setWidget(dock->widget());
        dock->setWidget(area);
    };

    m_colorDock = new ColorDock(this);
    m_guideDock = new GuideDock(this);
    m_guideDock->setCanvas(m_canvas);
    m_layerDock = new LayerDock(this);
    m_layerDock->setDocument(m_document);
    m_magicWandDock = new MagicWandDock(this);
    // Se enlaza con la herramienta cuando esta se activa (toolChanged);
    // arranca oculta y sin puntero, igual que al elegir otro pincel.
    m_magicWandDock->hide();
    connect(m_layerDock, &LayerDock::documentChanged, m_canvas,
            &CanvasWidget::notifyDocumentChanged);
    // Cualquier cosa que repinte el lienzo puede haber cambiado el mazo: la
    // lista de capas se refresca desde aquí en vez de en cada sitio.
    connect(m_canvas, &CanvasWidget::contentChanged, m_layerDock,
            &LayerDock::onContentChanged);

    makeScrollable(m_colorDock);
    makeScrollable(m_guideDock);
    // El árbol de capas no pasa por un QScrollArea: se gestiona sus propias
    // barras y con el scroll encima pelearía con el del dock.
    makeScrollable(m_magicWandDock);

    // La línea de tiempo va abajo y nace oculta. No va por un QScrollArea
    // externo porque lleva el suyo para la tira de fotogramas, y no tabifica
    // con la pila de la derecha: compartida esa franja, la mitad de las capas
    // se quedaría sin sitio.
    m_animationDock = new AnimationDock(this);
    m_animationDock->setDocument(m_document);
    connect(m_animationDock, &AnimationDock::frameChanged, this, [this](int) {
        m_layerDock->refresh();
        m_canvas->notifyDocumentChanged();
    });
    // La cebolla se pinta en el lienzo; el dock solo es el dial que la manda.
    connect(m_animationDock, &AnimationDock::onionChanged, m_canvas,
            &CanvasWidget::setOnionRadius);
    m_canvas->setOnionRadius(m_animationDock->onionRadius());
    // Lo que se pinta en el fotograma de siempre es lo que se pinta en el
    // documento: la miniatura de la tira se caduca por aquí.
    connect(m_canvas, &CanvasWidget::contentChanged, m_animationDock,
            &AnimationDock::onContentChanged);
    addDockWidget(Qt::BottomDockWidgetArea, m_animationDock);
    m_animationDock->hide();

    addDockWidget(Qt::RightDockWidgetArea, m_colorDock);
    addDockWidget(Qt::RightDockWidgetArea, m_guideDock);
    addDockWidget(Qt::RightDockWidgetArea, m_layerDock);
    addDockWidget(Qt::RightDockWidgetArea, m_magicWandDock);

    // Pestañas por defecto: comparten el mismo espacio a plena altura en
    // lugar de comprimirse una encima de otra.
    setDockOptions(QMainWindow::AnimatedDocks | QMainWindow::AllowNestedDocks
                   | QMainWindow::AllowTabbedDocks);
    tabifyDockWidget(m_colorDock, m_guideDock);
    tabifyDockWidget(m_guideDock, m_layerDock);
    tabifyDockWidget(m_layerDock, m_magicWandDock);
    m_colorDock->raise();
}

void MainWindow::createWindowMenu()
{
    QMenu *windowMenu = menuBar()->addMenu(QStringLiteral("&Ventana"));

    // Mostrar/ocultar cada dock (también permite reabrir los cerrados).
    windowMenu->addAction(m_colorDock->toggleViewAction());
    windowMenu->addAction(m_guideDock->toggleViewAction());
    windowMenu->addAction(m_layerDock->toggleViewAction());
    windowMenu->addAction(m_magicWandDock->toggleViewAction());
    windowMenu->addSeparator();
    // "Ventana → Animación": es lo que convierte el programa en uno de
    // animación, o lo devuelve a un lienzo a secas.
    windowMenu->addAction(m_animationDock->toggleViewAction());
    windowMenu->addSeparator();

    QAction *tabAll = windowMenu->addAction(QStringLiteral("Agrupar en pestañas"));
    connect(tabAll, &QAction::triggered, this, [this] {
        tabifyDockWidget(m_colorDock, m_guideDock);
        tabifyDockWidget(m_guideDock, m_layerDock);
        tabifyDockWidget(m_layerDock, m_magicWandDock);
        m_magicWandDock->hide();
        m_colorDock->raise();
    });

    QAction *restore = windowMenu->addAction(QStringLiteral("Restablecer diseño"));
    connect(restore, &QAction::triggered, this, [this] {
        for (QDockWidget *dock : { static_cast<QDockWidget *>(m_colorDock),
                                   static_cast<QDockWidget *>(m_guideDock),
                                   static_cast<QDockWidget *>(m_layerDock),
                                   static_cast<QDockWidget *>(m_magicWandDock) }) {
            dock->setFloating(false);
            dock->show();
        }
        m_magicWandDock->hide();
        addDockWidget(Qt::RightDockWidgetArea, m_colorDock);
        addDockWidget(Qt::RightDockWidgetArea, m_guideDock);
        addDockWidget(Qt::RightDockWidgetArea, m_layerDock);
        addDockWidget(Qt::RightDockWidgetArea, m_magicWandDock);
        tabifyDockWidget(m_colorDock, m_guideDock);
        tabifyDockWidget(m_guideDock, m_layerDock);
        tabifyDockWidget(m_layerDock, m_magicWandDock);
        m_colorDock->raise();
        // La línea de tiempo vuelve a su sitio y otra vez cerrada: así viene
        // de fábrica.
        addDockWidget(Qt::BottomDockWidgetArea, m_animationDock);
        m_animationDock->hide();
    });
}

void MainWindow::createStatusBar()
{
    m_zoomLabel = new QLabel(this);
    statusBar()->addPermanentWidget(m_zoomLabel);
    updateZoomLabel(m_canvas->zoomFactor());
    statusBar()->showMessage(
        QStringLiteral("B/E/G/M/I/H/Z/U/W/S/L/K/P/C: herramientas · Tab: modo enfoque · Ctrl+Espacio: zoom · Botón derecho: rueda · , / . : fotogramas · Alt+P: reproducir"),
        6000);}

void MainWindow::connectColorToBrush()
{
    connect(m_colorDock, &ColorDock::colorChanged, this,
            [this](const QColor &color) {
                m_toolManager->brushSettings().setColor(color);
            });
    connect(m_colorDock, &ColorDock::secondaryColorChanged, this,
            [this](const QColor &color) {
                m_toolManager->brushSettings().setSecondaryColor(color);
            });
    connect(m_toolManager, &ToolManager::brushColorChanged, m_colorDock,
            &ColorDock::setColor);
    m_toolManager->brushSettings().setColor(m_colorDock->currentColor());
    m_toolManager->brushSettings().setSecondaryColor(m_colorDock->secondaryColor());
}

void MainWindow::updateTitle()
{
    const QString name = m_document ? m_document->name() : QStringLiteral("Sin título");
    if (m_currentFilePath.isEmpty())
        setWindowTitle(QStringLiteral("%1 — NaixStudioPaint").arg(name));
    else
        setWindowTitle(QStringLiteral("%1 — NaixStudioPaint").arg(m_currentFilePath));
}

bool MainWindow::openFile(const QString &path)
{
    QString error;
    Document *loaded = new Document;

    if (KraReader::isKraPath(path)) {
        // Soporte experimental: avisamos antes de intentar nada.
        QMessageBox::warning(
            this, QStringLiteral("Soporte experimental"),
            QStringLiteral("Precaución: el soporte para archivos de Krita está "
                           "en estado experimental, cualquier problema, por "
                           "favor reportar."));
        if (!KraReader::load(*loaded, path, &error)) {
            QMessageBox::critical(this, QStringLiteral("Error al abrir"),
                                  QStringLiteral("No se pudo abrir %1:\n%2").arg(path, error));
            delete loaded;
            return false;
        }
        if (!error.isEmpty())
            QMessageBox::warning(this, QStringLiteral("Aviso al abrir"), error);
        // El .kra NO se toca: el documento queda "huérfano" y Guardar como
        // propondrá un .nsp nuevo con el mismo nombre.
        adoptDocument(loaded, QString());
        addRecentFile(path);
        statusBar()->showMessage(QStringLiteral("%1 capas cargadas desde Krita")
                                     .arg(m_document->layerCount()), 5000);
        return true;
    }

    if (ClipReader::isClipPath(path)) {
        // Soporte experimental, igual que el .kra: se avisa antes de intentar nada.
        QMessageBox::warning(
            this, QStringLiteral("Soporte experimental"),
            QStringLiteral("Precaución: el soporte para archivos de CLIP STUDIO PAINT "
                           "está en estado experimental, cualquier problema, por "
                           "favor reportar."));
        if (!ClipReader::load(*loaded, path, &error)) {
            QMessageBox::critical(this, QStringLiteral("Error al abrir"),
                                  QStringLiteral("No se pudo abrir %1:\n%2").arg(path, error));
            delete loaded;
            return false;
        }
        if (!error.isEmpty())
            QMessageBox::warning(this, QStringLiteral("Aviso al abrir"), error);
        // El .clip NO se toca: el documento queda huérfano y Guardar como
        // propondrá un .nsp nuevo con el mismo nombre.
        adoptDocument(loaded, QString());
        addRecentFile(path);
        statusBar()->showMessage(QStringLiteral("%1 capas cargadas desde CLIP STUDIO")
                                     .arg(m_document->layerCount()), 5000);
        return true;
    }

    if (GifReader::isGifPath(path)) {
        // Soporte experimental, igual que el .kra: se avisa antes de intentar nada.
        QMessageBox::warning(
            this, QStringLiteral("Soporte experimental"),
            QStringLiteral("Precaución: el soporte para la importación de GIF está "
                           "en estado experimental, cualquier problema, por "
                           "favor reportar."));
        int fps = 0;
        if (!GifReader::load(*loaded, path, &error, &fps)) {
            QMessageBox::critical(this, QStringLiteral("Error al abrir"),
                                  QStringLiteral("No se pudo abrir %1:\n%2").arg(path, error));
            delete loaded;
            return false;
        }
        if (!error.isEmpty())
            QMessageBox::warning(this, QStringLiteral("Aviso al abrir"), error);
        // El .gif NO se toca: el documento queda huérfano y Guardar como
        // propondrá un .nsp nuevo con el mismo nombre.
        adoptDocument(loaded, QString());
        addRecentFile(path);
        // Después de adoptar, que `setDocument` de la línea de tiempo ya tiene
        // la tira hecha y puede rearmar el reloj con la cadencia del archivo.
        m_animationDock->setFps(fps);
        statusBar()->showMessage(QStringLiteral("%1 fotogramas cargados desde el GIF, a %2 por segundo")
                                     .arg(m_document->frameCount()).arg(fps), 5000);
        return true;
    }

    if (!ProjectIO::load(*loaded, path, &error)) {
        QMessageBox::critical(this, QStringLiteral("Error al abrir"),
                              QStringLiteral("No se pudo abrir %1:\n%2").arg(path, error));
        delete loaded;
        return false;
    }
    // load puede devolver avisos (capas dañadas) con éxito.
    if (!error.isEmpty())
        QMessageBox::warning(this, QStringLiteral("Aviso al abrir"), error);
    adoptDocument(loaded, path);
    addRecentFile(path);
    return true;
}

void MainWindow::adoptDocument(Document *document, const QString &filePath)
{
    delete m_document;
    m_document = document;
    m_currentFilePath = filePath;
    m_canvas->setDocument(m_document);
    m_layerDock->setDocument(m_document);
    m_animationDock->setDocument(m_document);
    updateTitle();
}

void MainWindow::onNewDocument()
{
    QString name;
    int width = 1920;
    int height = 1080;
    if (!NewDocumentDialog::getNewDocument(this, name, width, height))
        return;

    adoptDocument(new Document(width, height, name), QString());
}

void MainWindow::onResizeCanvas()
{
    if (!m_document)
        return;
    int width = m_document->width();
    int height = m_document->height();
    ResizeAnchor anchor = ResizeAnchor::Center;
    if (!NewDocumentDialog::getResizeCanvas(this, width, height, anchor))
        return;

    m_document->resizeCanvas(width, height, anchor);
    // El lienzo nuevo no tiene nada que ver con las calcas del viejo.
    m_canvas->invalidateOnion();
    m_canvas->zoomToFit();
    m_layerDock->setDocument(m_document);
    m_canvas->notifyDocumentChanged();
}

void MainWindow::onOpenDocument()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Abrir proyecto"), QString(),
        QStringLiteral("Proyectos NaixStudioPaint (*.nsp);;Archivos de Krita (*.kra);;"
                       "Archivos de CLIP STUDIO PAINT (*.clip);;GIF animados (*.gif);;"
                       "Todos los archivos (*)"));
    if (!path.isEmpty())
        openFile(path);
}

void MainWindow::onSaveDocument()
{
    if (m_currentFilePath.isEmpty()) {
        onSaveDocumentAs();
        return;
    }
    QString error;
    if (!ProjectIO::save(*m_document, m_currentFilePath, &error)) {
        QMessageBox::critical(this, QStringLiteral("Error al guardar"), error);
        return;
    }
    addRecentFile(m_currentFilePath);
    statusBar()->showMessage(QStringLiteral("Guardado en %1").arg(m_currentFilePath), 3000);
}

void MainWindow::onSaveDocumentAs()
{
    QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Guardar proyecto"), m_document->name() + QStringLiteral(".nsp"),
        QStringLiteral("Proyectos NaixStudioPaint (*.nsp)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QStringLiteral(".nsp"), Qt::CaseInsensitive))
        path += QStringLiteral(".nsp");
    QString error;
    if (!ProjectIO::save(*m_document, path, &error)) {
        QMessageBox::critical(this, QStringLiteral("Error al guardar"), error);
        return;
    }
    // El documento solo "es" ese archivo si el guardado salió bien.
    m_currentFilePath = path;
    addRecentFile(path);
    updateTitle();
    statusBar()->showMessage(QStringLiteral("Guardado en %1").arg(path), 3000);
}

QRect MainWindow::exportRegion() const
{
    if (m_document->hasSelection())
        return m_document->selectionBounds();
    return m_document->contentBounds().toRect();
}

void MainWindow::onExportRegion()
{
    if (!m_document)
        return;

    const QRect region = exportRegion();
    if (region.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Exportar"),
                                 QStringLiteral("No hay contenido que exportar."));
        return;
    }

    QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Exportar región"),
        m_document->name() + QStringLiteral(".png"),
        QStringLiteral("Imagen PNG (*.png)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive))
        path += QStringLiteral(".png");

    const QImage composite = m_document->compositeImage();
    const QImage cropped = composite.copy(region);

    if (!cropped.save(path, "PNG")) {
        QMessageBox::critical(this, QStringLiteral("Error al exportar"),
                              QStringLiteral("No se pudo escribir %1").arg(path));
        return;
    }
    statusBar()->showMessage(
        QStringLiteral("Exportado %1×%2 a %3").arg(cropped.width()).arg(cropped.height()).arg(path),
        3000);
}

void MainWindow::onExportAll()
{
    if (!m_document)
        return;

    QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Exportar lienzo completo"),
        m_document->name() + QStringLiteral(".png"),
        QStringLiteral("Imagen PNG (*.png)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive))
        path += QStringLiteral(".png");

    const QImage composite = m_document->compositeImage();
    if (!composite.save(path, "PNG")) {
        QMessageBox::critical(this, QStringLiteral("Error al exportar"),
                              QStringLiteral("No se pudo escribir %1").arg(path));
        return;
    }
    statusBar()->showMessage(
        QStringLiteral("Lienzo exportado (%1×%2) a %3")
            .arg(composite.width()).arg(composite.height()).arg(path),
        3000);
}

int MainWindow::volcarSecuencia(const QString &dir, const QString &base, QString *error) const
{
    if (!m_document)
        return -1;
    const int n = m_document->frameCount();
    for (int i = 0; i < n; ++i) {
        const QImage cuadro = m_document->exportedFrame(i);
        const QString ruta = QDir(dir).filePath(
            QStringLiteral("%1_%2.png").arg(base).arg(i, 4, 10, QLatin1Char('0')));
        if (!cuadro.save(ruta, "PNG")) {
            if (error)
                *error = QStringLiteral("No se pudo escribir %1.").arg(ruta);
            return -1;
        }
    }
    return n;
}

bool MainWindow::confirmarSinExposiciones()
{
    bool hayQueDecirlo = false;
    for (int i = 0; i < m_document->frameCount() && !hayQueDecirlo; ++i)
        if (m_document->frameDuration(i) > 1)
            hayQueDecirlo = true;
    if (!hayQueDecirlo)
        return true;
    // Lo mismo para la secuencia de PNG que para el MP4: las dos salen de los
    // fotogramas por índice, así que un fotograma que dura tres golpes se
    // codifica una vez y se le da un golpe de reloj. El GIF no pasa por aquí
    // porque su retardo sí se calcula con la exposición.
    return QMessageBox::question(
               this, QStringLiteral("Exportar fotogramas"),
               QStringLiteral("La línea de tiempo tiene fotogramas que duran más de un "
                              "golpe de reloj.\n\nLa salida va por índices de fotograma, "
                              "sin expandirlos: la animación durará menos de lo que se ve "
                              "pantalla en adelante.\n\n¿Exportar así?"),
               QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes)
        == QMessageBox::Yes;
}

void MainWindow::onExportFrameSequence()
{
    if (!m_document)
        return;

    const QString carpetaSugerida = m_currentFilePath.isEmpty()
        ? QDir::homePath()
        : QFileInfo(m_currentFilePath).absolutePath();
    const QString dir = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Carpeta para la secuencia de PNG"), carpetaSugerida);
    if (dir.isEmpty())
        return;
    if (!confirmarSinExposiciones())
        return;

    QString error;
    const int escritos = volcarSecuencia(dir, m_document->name(), &error);
    if (escritos < 0) {
        QMessageBox::critical(this, QStringLiteral("Error al exportar"), error);
        return;
    }
    statusBar()->showMessage(
        QStringLiteral("%1 fotogramas en %2").arg(escritos).arg(dir), 5000);
}

void MainWindow::onExportGif()
{
    if (!m_document)
        return;

    QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Exportar GIF animado"),
        m_document->name() + QStringLiteral(".gif"),
        QStringLiteral("GIF animado (*.gif)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QStringLiteral(".gif"), Qt::CaseInsensitive))
        path += QStringLiteral(".gif");

    const int fps = m_animationDock->fps();
    GifWriter gif;
    if (!gif.open(path, m_document->width(), m_document->height())) {
        QMessageBox::critical(this, QStringLiteral("Error al exportar"), gif.lastError());
        return;
    }

    const int n = m_document->frameCount();
    for (int i = 0; i < n; ++i) {
        QImage cuadro = m_document->exportedFrame(i);
        if (m_document->backgroundColor().alpha() < 255) {
            // El GIF no tiene canal alfa: lo que estaba transparente se apoya
            // en blanco, que es lo que se vería en cualquier visor.
            QImage opaco(cuadro.size(), QImage::Format_ARGB32_Premultiplied);
            opaco.fill(Qt::white);
            QPainter p(&opaco);
            p.drawImage(0, 0, cuadro);
            p.end();
            cuadro = opaco;
        }
        // El retardo del formato va en centésimas, y un cero significa lo
        // contrario de lo que parece: nunca se pone.
        const int centesimas = qMax(1, m_document->frameDuration(i) * 100 / fps);
        if (!gif.addFrame(cuadro, centesimas)) {
            gif.finish();
            QMessageBox::critical(this, QStringLiteral("Error al exportar"), gif.lastError());
            return;
        }
    }
    if (!gif.finish()) {
        QMessageBox::critical(this, QStringLiteral("Error al exportar"), gif.lastError());
        return;
    }
    statusBar()->showMessage(
        QStringLiteral("%1 fotogramas a %2").arg(n).arg(path), 5000);
}

void MainWindow::onExportVideo()
{
    if (!m_document)
        return;

    const QString ffmpeg = VideoExporter::detect();
    if (ffmpeg.isEmpty()) {
        QMessageBox::information(
            this, QStringLiteral("Falta ffmpeg"),
            QStringLiteral("Para sacar un MP4 hace falta ffmpeg, que este programa no "
                           "empaqueta.\n\nInstálalo, o dinos dónde está en "
                           "Ajustes → Preferencias → ffmpeg.\n\nSin él se puede exportar "
                           "la secuencia de PNG y meterla en un vídeo con otro programa."));
        return;
    }
    if (m_document->frameCount() < 2) {
        QMessageBox::information(this, QStringLiteral("Exportar vídeo"),
                                 QStringLiteral("Un vídeo de un solo fotograma no es un "
                                                "vídeo: exporta un PNG."));
        return;
    }

    QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Exportar vídeo MP4"),
        m_document->name() + QStringLiteral(".mp4"),
        QStringLiteral("Vídeo MP4 (*.mp4)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QStringLiteral(".mp4"), Qt::CaseInsensitive))
        path += QStringLiteral(".mp4");
    if (!confirmarSinExposiciones())
        return;

    // Los PNG intermedios van a un directorio aparte bajo el temporal del
    // sistema y se borran al terminar, pase lo que pase con ffmpeg.
    const QString dir = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                            .filePath(QStringLiteral("naixstudio-paint-%1")
                                          .arg(QDateTime::currentMSecsSinceEpoch()));
    if (!QDir().mkpath(dir)) {
        QMessageBox::critical(this, QStringLiteral("Error al exportar"),
                              QStringLiteral("No se pudo crear %1 para los fotogramas "
                                             "intermedios.").arg(dir));
        return;
    }
    QString error;
    const int n = volcarSecuencia(dir, QStringLiteral("naix"), &error);
    if (n < 0) {
        QDir(dir).removeRecursively();
        QMessageBox::critical(this, QStringLiteral("Error al exportar"), error);
        return;
    }

    const int fps = m_animationDock->fps();
    QProgressDialog progreso(QStringLiteral("Codificando vídeo…"),
                             QStringLiteral("Cancelar"), 0, n, this);
    progreso.setWindowTitle(QStringLiteral("Exportar vídeo MP4"));
    progreso.setWindowModality(Qt::ApplicationModal);
    progreso.setMinimumDuration(0);
    progreso.setAutoReset(false);
    progreso.show();
    bool cancelado = false;
    connect(&progreso, &QProgressDialog::canceled, &progreso,
            [&cancelado, &progreso] { cancelado = true; progreso.hide(); });

    const bool ok = VideoExporter::encode(
        ffmpeg, dir, 0, n, fps, path, &error,
        [&progreso](int hecho, int total) {
            progreso.setValue(qMin(hecho, total));
        },
        [&cancelado, &progreso] { return cancelado || !progreso.isVisible(); });

    QDir(dir).removeRecursively();

    if (!ok) {
        if (!cancelado)
            QMessageBox::critical(this, QStringLiteral("Error al exportar"), error);
        return;
    }
    statusBar()->showMessage(
        QStringLiteral("%1 fotogramas a %2").arg(n).arg(path), 5000);
}

void MainWindow::onSetBrushTool()
{
    m_toolManager->setCurrentTool(ToolManager::ToolId::Brush);
    m_canvas->setCursor(m_toolManager->currentCursor());
}

void MainWindow::onSetEraserTool()
{
    m_toolManager->setCurrentTool(ToolManager::ToolId::Eraser);
    m_canvas->setCursor(m_toolManager->currentCursor());
}

void MainWindow::onSetFillTool()
{
    m_toolManager->setCurrentTool(ToolManager::ToolId::Fill);
    m_canvas->setCursor(m_toolManager->currentCursor());
}

void MainWindow::onSetSelectTool()
{
    m_toolManager->setCurrentTool(ToolManager::ToolId::Select);
    m_canvas->setCursor(m_toolManager->currentCursor());
}

void MainWindow::onSetEyedropperTool()
{
    m_toolManager->setCurrentTool(ToolManager::ToolId::Eyedropper);
    m_canvas->setCursor(m_toolManager->currentCursor());
}

void MainWindow::onSetHandTool()
{
    m_toolManager->setCurrentTool(ToolManager::ToolId::Hand);
    m_canvas->setCursor(m_toolManager->currentCursor());
}

void MainWindow::onSetZoomTool()
{
    m_toolManager->setCurrentTool(ToolManager::ToolId::Zoom);
    m_canvas->setCursor(m_toolManager->currentCursor());
}

void MainWindow::onSetGradientTool()
{
    m_toolManager->setCurrentTool(ToolManager::ToolId::Gradient);
    m_canvas->setCursor(m_toolManager->currentCursor());
}

void MainWindow::onSetMagicWandTool()
{
    m_toolManager->setCurrentTool(ToolManager::ToolId::MagicWand);
    m_canvas->setCursor(m_toolManager->currentCursor());
}

void MainWindow::onSetSmudgeTool()
{
    m_toolManager->setCurrentTool(ToolManager::ToolId::Smudge);
    m_canvas->setCursor(m_toolManager->currentCursor());
}

void MainWindow::onSetLassoTool()
{
    m_toolManager->setCurrentTool(ToolManager::ToolId::Lasso);
    m_canvas->setCursor(m_toolManager->currentCursor());
}

void MainWindow::onSetLiquifyTool()
{
    m_toolManager->setCurrentTool(ToolManager::ToolId::Liquify);
    m_canvas->setCursor(m_toolManager->currentCursor());
}

void MainWindow::onSetPenTool()
{
    m_toolManager->setCurrentTool(ToolManager::ToolId::Pen);
    m_canvas->setCursor(m_toolManager->currentCursor());
}

void MainWindow::onSetCloneStampTool()
{
    m_toolManager->setCurrentTool(ToolManager::ToolId::CloneStamp);
    m_canvas->setCursor(m_toolManager->currentCursor());
}

void MainWindow::onSetMoveTool()
{
    m_toolManager->setCurrentTool(ToolManager::ToolId::Move);
    m_canvas->setCursor(m_toolManager->currentCursor());
}

void MainWindow::onSetTextTool()
{
    m_toolManager->setCurrentTool(ToolManager::ToolId::Text);
    m_canvas->setCursor(m_toolManager->currentCursor());
}

void MainWindow::onCanvasKeyCommand(int key, Qt::KeyboardModifiers modifiers)
{
    Tool *tool = m_toolManager->currentTool();
    if (tool && tool->keyCommand(m_canvas, key, modifiers))
        return;
    // Esc no consumido por la herramienta: si hay contenido flotante se
    // restaura a su sitio y después se quita la selección.
    if (key == Qt::Key_Escape && m_document) {
        if (m_document->hasFloatingSelection())
            m_document->cancelFloating();
        m_document->clearSelection();
        m_canvas->notifyDocumentChanged();
    }
}

void MainWindow::onSetZoomToFit()
{
    m_canvas->zoomToFit();
}

void MainWindow::onSetZoomActual()
{
    m_canvas->zoomActualSize();
}

void MainWindow::onClearSelection()
{
    if (m_document) {
        // Confirmar el contenido flotante en lugar de descartarlo.
        if (m_document->hasFloatingSelection())
            m_document->commitFloating();
        m_document->clearSelection();
    }
    m_canvas->notifyDocumentChanged();
}

void MainWindow::onInvertSelection()
{
    if (!m_document)
        return;
    m_document->invertSelection();
    m_canvas->notifyDocumentChanged();
}

void MainWindow::onDeleteSelectionContent()
{
    if (!m_document || !m_document->hasSelection())
        return;
    m_document->pushUndo();
    if (m_document->hasFloatingSelection())
        m_document->commitFloating();
    Layer *layer = m_document->activeLayer();
    if (!layer || layer->locked())
        return;

    QPainter p(&layer->image());
    p.setCompositionMode(QPainter::CompositionMode_Clear);
    p.setClipRegion(m_document->selection());
    p.fillRect(layer->image().rect(), Qt::transparent);
    p.end();
    m_canvas->notifyDocumentChanged();
}

void MainWindow::onCopySelection()
{
    if (!m_document || !m_document->hasSelection())
        return;
    if (m_document->hasFloatingSelection())
        m_document->commitFloating();
    Layer *layer = m_document->activeLayer();
    if (!layer)
        return;

    const QRect bounds = m_document->selectionBounds();
    const QImage source = layer->image().copy(bounds);

    // Enmascarar los píxeles fuera de la selección (selecciones no rect).
    QImage out(bounds.size(), QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    QPainter p(&out);
    QRegion clip = m_document->selection();
    clip.translate(-bounds.topLeft());
    p.setClipRegion(clip);
    p.drawImage(0, 0, source);
    p.end();

    QApplication::clipboard()->setImage(out);
    statusBar()->showMessage(QStringLiteral("Selección copiada"), 2000);
}

void MainWindow::onPasteAsLayer()
{
    if (!m_document)
        return;
    const QImage img = QApplication::clipboard()->image();
    if (img.isNull()) {
        statusBar()->showMessage(QStringLiteral("El portapapeles no contiene imagen"), 2000);
        return;
    }

    const int w = m_document->width();
    const int h = m_document->height();
    QPoint offset((w - img.width()) / 2, (h - img.height()) / 2);
    if (m_document->hasSelection()) {
        if (m_document->hasFloatingSelection())
            m_document->commitFloating();
        const QRect b = m_document->selectionBounds();
        offset = b.topLeft();
    }

    m_document->addLayerWithImage(QStringLiteral("Pegado"), img, offset);

    m_layerDock->setDocument(m_document);
    m_canvas->notifyDocumentChanged();
    statusBar()->showMessage(QStringLiteral("Pegado como nueva capa"), 2000);
}

void MainWindow::onImportImage()
{
    if (!m_document)
        return;

    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Importar imagen"), QString(),
        QStringLiteral("Imágenes (*.png *.jpg *.jpeg *.bmp *.gif *.webp *.tiff);;Todos los archivos (*)"));
    if (!path.isEmpty())
        importImageFromPath(path);
}

void MainWindow::importImageFromPath(const QString &path)
{
    if (!m_document)
        return;

    QImage img(path);
    if (img.isNull()) {
        statusBar()->showMessage(QStringLiteral("No se pudo cargar la imagen"), 3000);
        return;
    }

    img = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);

    const int w = m_document->width();
    const int h = m_document->height();
    const QPoint offset((w - img.width()) / 2, (h - img.height()) / 2);

    QFileInfo fi(path);
    m_document->addLayerWithImage(fi.completeBaseName(), img, offset);

    m_layerDock->setDocument(m_document);
    m_canvas->notifyDocumentChanged();
    statusBar()->showMessage(
        QStringLiteral("Importada «%1» como nueva capa").arg(fi.fileName()), 3000);
}

void MainWindow::onToggleFocusMode()
{
    m_focusMode = !m_focusMode;
    setUiVisible(!m_focusMode);
}

void MainWindow::setUiVisible(bool visible)
{
    if (menuBar())
        menuBar()->setVisible(visible);
    for (QToolBar *tb : findChildren<QToolBar *>())
        tb->setVisible(visible);
    for (QDockWidget *dw : findChildren<QDockWidget *>())
        dw->setVisible(visible);
    if (statusBar())
        statusBar()->setVisible(visible);
}

void MainWindow::onShowPreferences()
{
    if (m_preferencesDialog.isNull()) {
        m_preferencesDialog = new PreferencesDialog(this);
        connect(m_preferencesDialog, &PreferencesDialog::themeChanged,
                this, &MainWindow::onThemeChanged);
        connect(m_preferencesDialog, &PreferencesDialog::ffmpegChanged,
                this, [this] {
                    m_actions.exportVideo->setEnabled(VideoExporter::isAvailable());
                });
    }
    m_preferencesDialog->show();
    m_preferencesDialog->raise();
    m_preferencesDialog->activateWindow();
}

void MainWindow::onUndo()
{
    if (!m_document)
        return;
    m_document->undo();
    // Un paso atrás puede devolver otro número de fotogramas y otro actual, y
    // toca los de al lado: la calca deja de valer.
    m_animationDock->refresh();
    m_canvas->invalidateOnion();
    m_canvas->notifyDocumentChanged();
}

void MainWindow::onRedo()
{
    if (!m_document)
        return;
    m_document->redo();
    m_animationDock->refresh();
    m_canvas->invalidateOnion();
    m_canvas->notifyDocumentChanged();
}

void MainWindow::onFrameFirst()
{
    m_animationDock->goFirst();
}

void MainWindow::onFramePrevious()
{
    m_animationDock->goPrevious();
}

void MainWindow::onFrameNext()
{
    m_animationDock->goNext();
}

void MainWindow::onFrameLast()
{
    m_animationDock->goLast();
}

void MainWindow::onTogglePlay()
{
    m_animationDock->togglePlay();
    m_actions.framePlay->setIcon(m_animationDock->playing() ? Icons::pause()
                                                            : Icons::play());
}

void MainWindow::onAddFrame()
{
    m_animationDock->addFrame();
}

void MainWindow::onDuplicateFrame()
{
    m_animationDock->duplicateFrame();
}

void MainWindow::onClearFrame()
{
    m_animationDock->clearFrame();
}

void MainWindow::onRemoveFrame()
{
    m_animationDock->removeFrame();
}

void MainWindow::onCarbonPaper()
{
    if (m_carbonPaper.isNull()) {
        m_carbonPaper = new CarbonPaperOverlay(m_canvas);
        connect(m_carbonPaper, &CarbonPaperOverlay::passThroughChanged,
                this, [this](bool passThrough) {
                    m_actions.carbonLock->setChecked(passThrough);
                });
    }
    m_carbonPaper->setVisible(true);
    m_carbonPaper->raise();
    // La primera vez se pide cargar la imagen de referencia.
    if (m_carbonPaper->imagePath().isEmpty())
        m_carbonPaper->loadImage();
}

void MainWindow::onToggleCarbonPassThrough()
{
    if (m_carbonPaper.isNull()) {
        onCarbonPaper();
        return;
    }
    if (!m_carbonPaper->isVisible())
        m_carbonPaper->show();
    const bool passThrough = !m_carbonPaper->passThrough();
    m_carbonPaper->setPassThrough(passThrough);
    m_actions.carbonLock->setChecked(passThrough);
}

void MainWindow::onThemeChanged(const QString &theme)
{
    applyTheme(theme);
}

void MainWindow::applyTheme(const QString &theme)
{
    const bool dark = theme == QLatin1String("dark");

    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    QPalette pal;
    const QColor window(dark ? QColor(38, 38, 40) : QColor(239, 239, 241));
    const QColor windowText(dark ? QColor(240, 240, 242) : QColor(24, 24, 29));
    const QColor base(dark ? QColor(28, 28, 30) : QColor(255, 255, 255));
    const QColor altBase(dark ? QColor(33, 33, 35) : QColor(244, 244, 246));
    const QColor button(dark ? QColor(48, 48, 51) : QColor(239, 239, 241));
    const QColor highlight(dark ? QColor(88, 118, 200) : QColor(52, 101, 164));
    const QColor tooltip(window);
    pal.setColor(QPalette::Window, window);
    pal.setColor(QPalette::WindowText, windowText);
    pal.setColor(QPalette::Base, base);
    pal.setColor(QPalette::AlternateBase, altBase);
    pal.setColor(QPalette::Text, windowText);
    pal.setColor(QPalette::Button, button);
    pal.setColor(QPalette::ButtonText, windowText);
    pal.setColor(QPalette::Highlight, highlight);
    pal.setColor(QPalette::HighlightedText, QColor(255, 255, 255));
    pal.setColor(QPalette::ToolTipBase, tooltip);
    pal.setColor(QPalette::ToolTipText, windowText);
    pal.setColor(QPalette::PlaceholderText,
                 dark ? QColor(140, 140, 146) : QColor(110, 110, 116));
    pal.setColor(QPalette::Disabled, QPalette::Text,
                 dark ? QColor(105, 105, 110) : QColor(160, 160, 166));
    pal.setColor(QPalette::Disabled, QPalette::ButtonText,
                 dark ? QColor(105, 105, 110) : QColor(160, 160, 166));
    QApplication::setPalette(pal);

    // Regenerar los iconos con el trazo/contorno del tema activo.
    m_actions.exportPng->setIcon(Icons::exportPng());
    m_actions.exportAll->setIcon(Icons::exportPng());
    m_actions.exportFrames->setIcon(Icons::exportPng());
    m_actions.exportGif->setIcon(Icons::exportGif());
    m_actions.exportVideo->setIcon(Icons::exportVideo());
    m_actions.brush->setIcon(Icons::brush());
    m_actions.eraser->setIcon(Icons::eraser());
    m_actions.fill->setIcon(Icons::fill());
    m_actions.select->setIcon(Icons::select());
    m_actions.eyedropper->setIcon(Icons::eyedropper());
    m_actions.hand->setIcon(Icons::hand());
    m_actions.zoomTool->setIcon(Icons::zoomTool());
    m_actions.gradient->setIcon(Icons::gradient());
    m_actions.magicWand->setIcon(Icons::magicWand());
    m_actions.smudge->setIcon(Icons::smudge());
    m_actions.lasso->setIcon(Icons::lasso());
    m_actions.liquify->setIcon(Icons::liquify());
    m_actions.pen->setIcon(Icons::pen());
    m_actions.cloneStamp->setIcon(Icons::cloneStamp());
    m_actions.moveTool->setIcon(Icons::move());
    m_actions.textTool->setIcon(Icons::text());
    m_actions.zoomFit->setIcon(Icons::zoomFit());
    m_actions.zoomActual->setIcon(Icons::zoomActual());
    m_actions.framePlay->setIcon(Icons::play());
    m_actions.frameAdd->setIcon(Icons::frameAdd());
    m_actions.frameDuplicate->setIcon(Icons::frameDuplicate());
    m_actions.frameClear->setIcon(Icons::frameClear());
    m_actions.frameRemove->setIcon(Icons::frameDelete());
    m_layerDock->applyTheme();
    m_animationDock->applyTheme();
}

void MainWindow::showRadialMenu(const QPoint &globalPos)
{
    m_radialMenu->clear();

    // Mapeo nombre -> (ToolId, slot, clave de icono).
    struct ToolEntry {
        const char *name;
        ToolManager::ToolId id;
        void (MainWindow::*slot)();
        const char *iconKey;
    };
    const ToolEntry tools[] = {
        { "Pincel",      ToolManager::ToolId::Brush,      &MainWindow::onSetBrushTool,      "brush" },
        { "Goma",        ToolManager::ToolId::Eraser,     &MainWindow::onSetEraserTool,     "eraser" },
        { "Relleno",     ToolManager::ToolId::Fill,       &MainWindow::onSetFillTool,       "fill" },
        { "Selección",   ToolManager::ToolId::Select,     &MainWindow::onSetSelectTool,     "select" },
        { "Varita",      ToolManager::ToolId::MagicWand,  &MainWindow::onSetMagicWandTool,  "magicWand" },
        { "Lazo",        ToolManager::ToolId::Lasso,      &MainWindow::onSetLassoTool,      "lasso" },
        { "Cuentagotas", ToolManager::ToolId::Eyedropper, &MainWindow::onSetEyedropperTool, "eyedropper" },
        { "Degradado",   ToolManager::ToolId::Gradient,   &MainWindow::onSetGradientTool,   "gradient" },
        { "Dedo",        ToolManager::ToolId::Smudge,     &MainWindow::onSetSmudgeTool,     "smudge" },
        { "Liquify",     ToolManager::ToolId::Liquify,    &MainWindow::onSetLiquifyTool,    "liquify" },
        { "Pluma",       ToolManager::ToolId::Pen,        &MainWindow::onSetPenTool,        "pen" },
        { "Clonar",      ToolManager::ToolId::CloneStamp, &MainWindow::onSetCloneStampTool, "cloneStamp" },
        { "Mover",       ToolManager::ToolId::Move,       &MainWindow::onSetMoveTool,       "move" },
        { "Texto",       ToolManager::ToolId::Text,       &MainWindow::onSetTextTool,       "text" },
        { "Mano",        ToolManager::ToolId::Hand,       &MainWindow::onSetHandTool,       "hand" },
        { "Zoom",        ToolManager::ToolId::Zoom,       &MainWindow::onSetZoomTool,       "zoomTool" },
    };

    for (int i = 0; i < PreferencesDialog::kRadialSlotCount; ++i) {
        const QString toolName = PreferencesDialog::radialSlotTool(i);
        if (toolName.isEmpty())
            continue;
        for (const ToolEntry &te : tools) {
            if (toolName == QLatin1String(te.name)) {
                m_radialMenu->addAction(
                    toolName, Icons::onDark(te.iconKey),
                    [this, slot = te.slot]() { (this->*slot)(); });
                break;
            }
        }
    }

    m_radialMenu->showAt(globalPos);
}

QStringList MainWindow::recentFiles() const
{
    QSettings settings;
    return settings.value(QStringLiteral("recentFiles")).toStringList();
}

void MainWindow::addRecentFile(const QString &path)
{
    if (path.isEmpty())
        return;
    const QString abs = QFileInfo(path).absoluteFilePath();
    QStringList files = recentFiles();
    files.removeAll(abs);
    files.prepend(abs);
    while (files.size() > 10)
        files.removeLast();
    QSettings settings;
    settings.setValue(QStringLiteral("recentFiles"), files);
    rebuildRecentFilesMenu();
}

void MainWindow::rebuildRecentFilesMenu()
{
    if (!m_recentFilesMenu)
        return;
    m_recentFilesMenu->clear();
    const QStringList files = recentFiles();
    if (files.isEmpty()) {
        QAction *none = m_recentFilesMenu->addAction(QStringLiteral("(vacío)"));
        none->setEnabled(false);
        return;
    }
    for (const QString &path : files) {
        const QString label = QFileInfo(path).fileName().isEmpty() ? path : QFileInfo(path).fileName();
        QAction *act = m_recentFilesMenu->addAction(label);
        act->setToolTip(path);
        act->setData(path);
        act->setEnabled(QFileInfo::exists(path));
        connect(act, &QAction::triggered, this, &MainWindow::openRecentFile);
    }
    m_recentFilesMenu->addSeparator();
    QAction *clearAct = m_recentFilesMenu->addAction(QStringLiteral("Limpiar lista"));
    connect(clearAct, &QAction::triggered, this, [this]() {
        QSettings settings;
        settings.remove(QStringLiteral("recentFiles"));
        rebuildRecentFilesMenu();
    });
}

void MainWindow::openRecentFile()
{
    QAction *act = qobject_cast<QAction *>(sender());
    if (!act)
        return;
    const QString path = act->data().toString();
    if (path.isEmpty())
        return;
    if (!QFileInfo::exists(path)) {
        QMessageBox::warning(this, QStringLiteral("Archivo no encontrado"),
                             QStringLiteral("El archivo ya no existe:\n%1").arg(path));
        QStringList files = recentFiles();
        files.removeAll(path);
        QSettings settings;
        settings.setValue(QStringLiteral("recentFiles"), files);
        rebuildRecentFilesMenu();
        return;
    }
    openFile(path);
}

void MainWindow::updateZoomLabel(qreal factor)
{
    if (m_zoomLabel)
        m_zoomLabel->setText(QStringLiteral("%1%").arg(qRound(factor * 100)));
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    QSettings ajustes;
    ajustes.setValue(QStringLiteral("ui/state"), saveState());
    event->accept();
}

void MainWindow::onQuit()
{
    close();
}

} // namespace nsp
