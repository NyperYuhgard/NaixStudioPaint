#pragma once

#include <QMainWindow>
#include <QPointer>
#include <QStringList>

class QAction;
class QLabel;
class QMenu;

namespace nsp {

class Document;
class CanvasWidget;
class ToolManager;
class LayerDock;
class AnimationDock;
class ColorDock;
class GuideDock;
class MagicWandDock;
class BrushOptionsBar;
class RadialMenu;
class PreferencesDialog;
class CarbonPaperOverlay;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    bool openFile(const QString &path);

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void onNewDocument();
    void onOpenDocument();
    void onImportImage();
    void importImageFromPath(const QString &path);
    void onSaveDocument();
    void onSaveDocumentAs();
    void onExportRegion();
    void onExportAll();
    void onExportFrameSequence();
    void onExportGif();
    void onExportVideo();
    void onResizeCanvas();
    void onInvertSelection();
    void onDeleteSelectionContent();
    void onCopySelection();
    void onPasteAsLayer();
    void onQuit();
    void onSetBrushTool();
    void onSetEraserTool();
    void onSetFillTool();
    void onSetSelectTool();
    void onSetEyedropperTool();
    void onSetHandTool();
    void onSetZoomTool();
    void onSetGradientTool();
    void onSetMagicWandTool();
    void onSetSmudgeTool();
    void onSetLassoTool();
    void onSetLiquifyTool();
    void onSetPenTool();
    void onSetCloneStampTool();
    void onSetMoveTool();
    void onSetTextTool();
    void openRecentFile();
    void onCanvasKeyCommand(int key, Qt::KeyboardModifiers modifiers);
    void onSetZoomToFit();
    void onSetZoomActual();
    void onToggleFocusMode();
    void onClearSelection();
    void onShowPreferences();
    void onUndo();
    void onRedo();
    void onFrameFirst();
    void onFramePrevious();
    void onFrameNext();
    void onFrameLast();
    void onTogglePlay();
    void onAddFrame();
    void onDuplicateFrame();
    void onClearFrame();
    void onRemoveFrame();
    void onCarbonPaper();
    void onToggleCarbonPassThrough();
    void onThemeChanged(const QString &theme);
    void updateZoomLabel(qreal factor);
    void showRadialMenu(const QPoint &globalPos);
    QRect exportRegion() const;

private:
    struct Actions {
        QAction *newDoc = nullptr;
        QAction *open = nullptr;
        QAction *importImage = nullptr;
        QAction *save = nullptr;
        QAction *saveAs = nullptr;
        QAction *exportPng = nullptr;
        QAction *exportRegion = nullptr;
        QAction *exportAll = nullptr;
        QAction *exportFrames = nullptr;
        QAction *exportGif = nullptr;
        QAction *exportVideo = nullptr;
        QAction *resizeCanvas = nullptr;
        QAction *invertSelection = nullptr;
        QAction *deleteContent = nullptr;
        QAction *copySelection = nullptr;
        QAction *pasteLayer = nullptr;
        QAction *quit = nullptr;
        QAction *brush = nullptr;
        QAction *eraser = nullptr;
        QAction *fill = nullptr;
        QAction *select = nullptr;
        QAction *eyedropper = nullptr;
        QAction *hand = nullptr;
        QAction *zoomTool = nullptr;
        QAction *gradient = nullptr;
        QAction *magicWand = nullptr;
        QAction *smudge = nullptr;
        QAction *lasso = nullptr;
        QAction *liquify = nullptr;
        QAction *pen = nullptr;
        QAction *cloneStamp = nullptr;
        QAction *moveTool = nullptr;
        QAction *textTool = nullptr;
        QAction *zoomFit = nullptr;
        QAction *zoomActual = nullptr;
        QAction *focusMode = nullptr;
        QAction *clearSelection = nullptr;
        QAction *preferences = nullptr;
        QAction *undo = nullptr;
        QAction *redo = nullptr;
        QAction *frameFirst = nullptr;
        QAction *framePrev = nullptr;
        QAction *framePlay = nullptr;
        QAction *frameNext = nullptr;
        QAction *frameLast = nullptr;
        QAction *frameAdd = nullptr;
        QAction *frameDuplicate = nullptr;
        QAction *frameClear = nullptr;
        QAction *frameRemove = nullptr;
        QAction *carbonPaper = nullptr;
        QAction *carbonLock = nullptr;
    } m_actions;

    void createActions();
    void createMenus();
    void createToolBar();
    void createDocks();
    void createWindowMenu();
    void createStatusBar();
    void rebuildRecentFilesMenu();
    void addRecentFile(const QString &path);
    QStringList recentFiles() const;
    /// Reemplaza el documento actual y refresca canvas, docks y título.
    /// `filePath` vacío significa "documento sin archivo asociado".
    void adoptDocument(Document *document, const QString &filePath);
    void updateTitle();
    void connectColorToBrush();
    void setUiVisible(bool visible);
    void applyTheme(const QString &theme);
    /// Escribe todos los fotogramas en `dir` como `<base>_%04d.png`, con el
    /// fondo del documento puesto. Devuelve cuántos salieron, o -1 con el
    /// motivo en `error`.
    int volcarSecuencia(const QString &dir, const QString &base, QString *error) const;
    /// true si alguien dijo que sí a escribir un archivo por fotograma sin
    /// expandir las exposiciones de la línea de tiempo.
    bool confirmarSinExposiciones();

    Document *m_document = nullptr;
    CanvasWidget *m_canvas = nullptr;
    ToolManager *m_toolManager = nullptr;
    LayerDock *m_layerDock = nullptr;
    AnimationDock *m_animationDock = nullptr;
    ColorDock *m_colorDock = nullptr;
    GuideDock *m_guideDock = nullptr;
    MagicWandDock *m_magicWandDock = nullptr;
    BrushOptionsBar *m_brushBar = nullptr;
    RadialMenu *m_radialMenu = nullptr;
    QPointer<CarbonPaperOverlay> m_carbonPaper;

    QString m_currentFilePath;
    QMenu *m_recentFilesMenu = nullptr;
    QLabel *m_zoomLabel = nullptr;
    bool m_focusMode = false;
    QPointer<PreferencesDialog> m_preferencesDialog;
};

} // namespace nsp
