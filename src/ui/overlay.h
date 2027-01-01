#pragma once

#include "../model/history.h"
#include "../pdf/pdf_pages.h"
#include "panels.h"
#include "tool_panel.h"
#include "tool_tag.h"
#include "toolbar.h"

#include <QElapsedTimer>
#include <QLineEdit>
#include <QTimer>
#include <QWidget>
#include <map>

// The one window of InkDesk. It covers the screen and holds:
//  - quick ink (temporary, the whole screen), and
//  - inside the "frame", an optional whiteboard or PDF session.
class Overlay : public QWidget {
public:
    // Quick is the "Default" mode: only the screen overlay, never saved.
    enum class Mode { Quick, Board, Pdf };

    Overlay();

    // Window and modes
    void toggleDrawMode();  // draw, or let clicks through to other apps
    void toggleOverlay();   // show / hide everything
    void toggleSheet();     // whiteboard or PDF; Default: the background
    void toggleTools();     // toolbar and tool panel
    bool hasSheet() const { return mode != Mode::Quick; }
    bool isSheetShown() const { return hasSheet() && !sheetHidden; }
    bool isBackgroundShown() const { return backgroundShown; }
    void bringToFront();
    bool isDrawMode() const { return !pointerMode; }
    bool isHere() const;    // shown on the desktop you are looking at

    // Editing
    void clearDesk();
    void undo();
    void redo();
    void paste();
    void zoomBy(qreal factor, QPointF around);
    void fitAll();
    void actualSize();

    // Sessions. Nothing is written to disk until you choose Save.
    void chooseMode(Mode next);
    void newBoard();
    void newNotebook();  // blank PDF pages
    void openSession();
    bool openPath(const QString &path);
    void save();  // asks where
    bool saveTo(const QString &path);
    void endSession();
    void turnPages(int direction);

    // Settings
    // Set by main(): registers the system-wide shortcuts with macOS.
    std::function<bool(const QString &show, const QString &sheet)> useHotkeys;
    bool applyHotkeys();
    QString showKey() const { return settings.showKey; }
    QString sheetKey() const { return settings.sheetKey; }
    void showSettings();
    void resetToOriginal();
    void startResize();
    void finishResize();
    void quit();

    QStringList recentFiles() const;
    void clearRecent();

protected:
    bool event(QEvent *event) override;
    void paintEvent(QPaintEvent *) override;
    void tabletEvent(QTabletEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    friend struct OverlayTest;

    struct View {
        qreal zoom = 1;
        QPointF offset;
    };
    // Where a point on screen lands: which surface, and how to map to it.
    struct Target {
        History *history = nullptr;
        QTransform toScreen;
    };
    // The finished ink of one surface, kept so it is not redrawn every frame.
    struct Cached {
        quint64 revision = 0;
        quint64 rewritten = 0;
        int drawn = 0;       // how many old and live actions are in the picture
        quint64 hidden = 0;  // the object being dragged is left out
        QTransform toScreen;
        QRectF clip;
        QImage image;
    };
    struct Fading {
        Action action;  // in screen coordinates
        qint64 born;
    };

    // What you are drawing with
    Tool tool = Tool::Brush;
    Tool brushTool = Tool::Brush;
    Tool shapeTool = Tool::Arrow;
    int color = 0;
    qreal sizes[toolCount];   // each tool remembers its own
    int textures[toolCount];
    quint64 nextId = 1;

    // Surfaces
    Mode mode = Mode::Quick;
    History quickInk, boardInk;
    View quickView, boardView, pdfView;
    PdfPages pdf;
    std::map<int, History> pageInk;  // std::map keeps addresses stable
    int firstPage = 0;
    bool spread = true;
    QString sessionPath, pdfPath;
    bool sessionChanged = false;
    bool sheetHidden = false;
    bool backgroundShown = false;  // Default mode tint (Cmd+E)
    bool stayed = false;  // you pressed Cancel instead of closing

    // Questions for the user. Tests replace them, so no dialog opens.
    enum class Unsaved { Save, Discard, Cancel };
    std::function<Unsaved()> askUnsaved;
    std::function<QString(const QString &suggestion)> askSavePath;
    std::map<const History *, Cached> cache;
    QVector<QVector<History *>> undoOrder, redoOrder;

    // Input state
    bool pointerMode = false;
    bool drawing = false;
    bool erasingWithPenTail = false;
    bool panning = false;
    bool spaceHeld = false;
    QPointF lastPos, cursorPos;
    Action current;
    Target target;

    // Selection
    History *selectedHistory = nullptr;
    QTransform selectedTransform;
    Action selected;
    bool moving = false, sizing = false, selectionChanged = false;

    // Fade pen and laser
    QVector<Fading> fading;
    QElapsedTimer clock;
    QTimer fadeTimer;
    QTimer settleTimer;  // running while you pan or zoom

    // Frame and panels
    QRectF framePart{0, 0, 1, 1};  // as a share of the window
    bool resizing = false;
    bool toolbarWasShown = true;
    int dragHandle = -1;
    QString lastSnap;
    int snapStep = 0;
    BoardStyle style;
    AppSettings settings;
    Toolbar *toolbar;
    BoardPanel *panel;
    ToolPanel *toolPanel;
    ModeBadge *badge;
    ToolTag *toolTag;
    SessionBar *bar;
    QLineEdit *editor;
    Target textTarget;
    QPointF textPosition;

    QRectF frame() const;
    void setFrame(const QRectF &rect);
    void snapFrame(const QString &where);
    void fitFrameToSpread();
    QRectF handleRect(int index) const;
    QHash<QString, QRectF> snapButtons() const;

    QTransform viewTransform(const View &view, QPointF origin) const;
    View &viewAt(QPointF screen);
    Target targetAt(QPointF screen);
    QVector<int> visiblePages() const;
    QTransform pageTransform(int page) const;
    QRectF pageRect(int page) const;  // where the page is on screen
    bool exportPdf(const QString &path);
    void forgetSessionUndo();
    History &page(int index);
    QVector<History *> surfaces();

    void press(QPointF position, qreal pressure, Qt::KeyboardModifiers modifiers);
    void drag(QPointF position, qreal pressure, Qt::KeyboardModifiers modifiers);
    void release();
    static Action &copied();  // the object copied with Cmd+C
    void commit(History *history, const Action &action);
    void remember(const QVector<History *> &changed);
    void selectAt(QPointF screen);
    void deselect();
    void applySelection();
    void deleteSelection();
    void duplicateSelection();
    void nudgeSelection(QPointF screenDelta);
    void startText(QPointF screen);
    void finishText(bool keep);
    void setTool(Tool next);
    void nextColor();
    void nextWidth(int step);
    void useVisibleColor();
    void toolbarClicked(ToolButton button);

    void paintBackground(QPainter &p, const QRectF &area);
    void paintSurface(QPainter &p, const History &history,
                      const QTransform &toScreen, const QRectF &clip);
    void paintPages(QPainter &p);
    void paintSelection(QPainter &p);
    void paintResize(QPainter &p);
    void refresh();

    bool hasUnsavedInk() const;
    bool mayClose();  // offers to save; false means "stay"
    QString savePathSuggestion() const;
    void withDialog(const std::function<void()> &run);
    void updateCursor();
    void moveTag(QPointF pointer);
    void takeKeyboard();
    void leaveSession();
    bool loadBoard(const QString &path);
    bool loadPdf(const QString &path, const QString &notes);
    void addRecent(const QString &path);
    void loadSettings();
    void saveSettings();
    void applySettings();
    void warn(const QString &message);
};
