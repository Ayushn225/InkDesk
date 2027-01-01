// Drives the window with made-up pen and key events. Run: ctest --test-dir build
#include "../src/app/hotkeys.h"
#include "../src/io/board_file.h"
#include "../src/io/zip.h"
#include "../src/ui/overlay.h"

#include <QApplication>
#include <QClipboard>
#include <QJsonArray>
#include <QKeyEvent>
#include <QPdfDocument>
#include <QPdfWriter>
#include <QSettings>
#include <QTemporaryDir>
#include <cstdio>

static int failures = 0;
#define CHECK(condition)                                              \
    do {                                                              \
        if (!(condition)) {                                           \
            std::printf("FAIL line %d: %s\n", __LINE__, #condition);  \
            ++failures;                                               \
        }                                                             \
    } while (false)

struct OverlayTest {
    Overlay &o;

    void key(int code, Qt::KeyboardModifiers m = Qt::NoModifier) {
        QKeyEvent e(QEvent::KeyPress, code, m);
        o.keyPressEvent(&e);
    }
    void line(QPointF from, QPointF to, Qt::KeyboardModifiers m = Qt::NoModifier) {
        o.press(from, 0.5, m);
        for (int i = 1; i <= 10; ++i) {
            o.drag(from + (to - from) * i / 10.0, 0.1 * i, m);
        }
        o.release();
    }
    int alpha(QPoint at) {  // is there ink at this screen point?
        History &h = o.mode == Overlay::Mode::Board ? o.boardInk : o.quickInk;
        QImage image(o.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter p(&image);
        o.paintSurface(p, h, o.targetAt(at).toScreen, QRectF(o.rect()));
        p.end();
        return qAlpha(image.pixel(at));
    }
    bool tagHas(const QColor &color) {
        QImage image = o.toolTag->grab().toImage().convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                if (image.pixel(x, y) == color.rgba()) {
                    return true;
                }
            }
        }
        return false;
    }
    int backgroundAlpha() {  // at an empty spot of the screen
        QImage image(o.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        o.render(&image, QPoint(), QRegion(), QWidget::DrawChildren);
        return qAlpha(image.pixel(1000, 700));
    }
    void picture(const QString &folder, const QString &name) {
        if (!folder.isEmpty()) {
            o.grab().save(folder + "/" + name + ".png");
        }
    }

    void undoAndBake() {
        o.tool = Tool::Pen;
        for (int i = 0; i < 35; ++i) {
            line({200, 100.0 + i * 12}, {400, 100.0 + i * 12});
        }
        CHECK(o.quickInk.live.size() == 30);
        CHECK(!o.quickInk.old.isEmpty());
        for (int i = 0; i < 40; ++i) key(Qt::Key_Z, Qt::ControlModifier);
        CHECK(o.quickInk.live.isEmpty());
        CHECK(alpha({300, 100}) > 200);      // locked ink stays
        CHECK(alpha({300, 100 + 34 * 12}) == 0);
        key(Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        CHECK(o.quickInk.live.size() == 1);
        key(Qt::Key_K, Qt::ControlModifier);
        CHECK(alpha({300, 100}) == 0);
        key(Qt::Key_Z, Qt::ControlModifier);  // clear can be undone
        CHECK(alpha({300, 100}) > 200);
        key(Qt::Key_K, Qt::ControlModifier);
    }

    // Moving an old stroke, then drawing more, must not leave a copy behind.
    void undoAfterMove() {
        History h;
        auto stroke = [](quint64 id, qreal y) {
            Action a;
            a.id = id;
            a.points = {{{0, y}, 1}, {{50, y}, 1}};
            return a;
        };
        for (int i = 1; i <= 30; ++i) h.add(stroke(i, i * 10));
        h.replace(stroke(1, 500));
        h.add(stroke(31, 600));
        h.undo();
        h.undo();
        CHECK(h.old.isEmpty() && h.live.size() == 30);
        CHECK(h.live.first().points.first().position.y() == 10);
        h.redo();
        h.redo();
        for (int i = 32; i <= 90; ++i) h.add(stroke(i, 700));
        CHECK(h.live.size() == 30);  // locking catches up once the move is old
    }

    void shortcuts() {
        unsigned key = 0, modifiers = 0;
        CHECK(toMacKey("Ctrl+Alt+A", key, modifiers));
        CHECK(toMacKey("Meta+Shift+F5", key, modifiers));
        CHECK(!toMacKey("A", key, modifiers));        // would swallow typing
        CHECK(!toMacKey("Shift+A", key, modifiers));
        CHECK(!toMacKey("Ctrl+Left", key, modifiers));
        CHECK(!toMacKey("", key, modifiers));
        CHECK(!shortcutsClash("Ctrl+Alt+A", "Ctrl+E"));
        CHECK(shortcutsClash("Ctrl+E", "Ctrl+E"));
        CHECK(shortcutsClash("Ctrl+S", "Ctrl+E"));    // Save already uses it
    }

    // A stroke must look the same after it leaves the undo list.
    void oldInkStaysSharp() {
        o.quickInk = History();
        o.undoOrder.clear();
        o.quickView = {1.37, {0.3, 0.7}};  // zoomed, and between two pixels
        o.tool = Tool::Pen;
        auto firstStroke = [this] {
            QImage image(o.size(), QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QPainter p(&image);
            o.paintSurface(p, o.quickInk, o.viewTransform(o.quickView, {}), QRectF(o.rect()));
            p.end();
            return image.copy(80, 80, 340, 140);
        };
        line({100, 100}, {400, 200});
        QImage fresh = firstStroke();
        for (int i = 0; i < 35; ++i) {
            line({600, 100.0 + i * 12}, {800, 100.0 + i * 12});
        }
        CHECK(firstStroke() == fresh);
        o.zoomBy(1.5, {200, 150});  // moving: the old picture is stretched
        CHECK(o.settleTimer.isActive());
        firstStroke();
        CHECK(o.cache[&o.quickInk].toScreen != o.viewTransform(o.quickView, {}));
        o.settleTimer.stop();  // stopped: drawn sharply again
        firstStroke();
        CHECK(o.cache[&o.quickInk].toScreen == o.viewTransform(o.quickView, {}));
        o.quickView = {};
        o.quickInk = History();
        o.undoOrder.clear();
    }

    void toolsAndSelection(const QString &shots) {
        o.quickInk = History();
        o.undoOrder.clear();
        const int keys[] = {Qt::Key_B, Qt::Key_P, Qt::Key_H, Qt::Key_A, Qt::Key_R,
                            Qt::Key_D, Qt::Key_O, Qt::Key_S};
        int row = 0;
        for (int k : keys) {
            key(k);
            key(Qt::Key_7);
            line({150.0, 120.0 + row * 80}, {330.0, 170.0 + row * 80});
            ++row;
        }
        CHECK(o.quickInk.live.size() == 8);
        CHECK(o.quickInk.live[3].tool == Tool::Arrow);
        key(Qt::Key_P);  // back to the last brush type
        CHECK(o.tool == Tool::Pen);
        key(Qt::Key_P);
        CHECK(o.tool == Tool::Pencil);
        key(Qt::Key_P);
        CHECK(o.tool == Tool::FadePen);
        key(Qt::Key_P);
        CHECK(o.tool == Tool::Brush);
        key(Qt::Key_P);
        key(Qt::Key_P);
        key(Qt::Key_P);
        CHECK(o.tool == Tool::FadePen);
        line({500, 120}, {700, 120});
        CHECK(o.quickInk.live.size() == 8 && o.fading.size() == 1);  // not kept
        key(Qt::Key_P, Qt::ControlModifier);
        CHECK(o.tool == Tool::Pen);
        line({500, 200}, {700, 207}, Qt::ShiftModifier);  // snaps to 0 degrees
        CHECK(qAbs(o.quickInk.live.last().points.last().position.y() - 200) < 1);

        key(Qt::Key_T);
        o.press({500, 300}, 0.5, {});
        o.release();
        o.editor->setText("hello");
        o.finishText(true);
        CHECK(o.quickInk.live.last().text == "hello");

        key(Qt::Key_E);
        line({600, 170}, {600, 230});
        CHECK(alpha({600, 200}) == 0);
        CHECK(alpha({560, 200}) > 200);

        key(Qt::Key_V);
        o.press({520, 200}, 0.5, {});
        o.drag({520, 420}, 0.5, {});
        o.release();
        CHECK(o.selectedHistory != nullptr);
        CHECK(alpha({560, 420}) > 200);  // the line moved down
        int count = o.quickInk.live.size();
        key(Qt::Key_D, Qt::ControlModifier);
        CHECK(o.quickInk.live.size() == count + 1);
        key(Qt::Key_Backspace);
        CHECK(o.quickInk.live.size() == count);
        key(Qt::Key_Z, Qt::ControlModifier);
        CHECK(o.quickInk.live.size() == count + 1);

        QImage screenshot(200, 100, QImage::Format_ARGB32);
        screenshot.fill(Qt::yellow);
        QGuiApplication::clipboard()->setImage(screenshot);
        o.cursorPos = {700, 500};
        key(Qt::Key_V, Qt::ControlModifier);
        CHECK(o.quickInk.live.last().tool == Tool::Image);
        picture(shots, "quick");
    }

    void click(QWidget *widget, QPoint at) {
        QMouseEvent press(QEvent::MouseButtonPress, at, widget->mapToGlobal(at),
                          Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent release(QEvent::MouseButtonRelease, at, widget->mapToGlobal(at),
                            Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(widget, &press);
        QApplication::sendEvent(widget, &release);
    }

    void toolbarAndPanel(const QString &shots) {
        // Hovering names every button, including the last ones
        QLabel *hint = o.findChild<QLabel *>("hint");
        for (ToolButton b : {ToolButton::Clear, ToolButton::Collapse}) {
            QPoint at = o.toolbar->buttonRect(b).center();
            QMouseEvent move(QEvent::MouseMove, at, o.toolbar->mapToGlobal(at),
                             Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(o.toolbar, &move);
            CHECK(hint->isVisible());
            CHECK(hint->text() == (b == ToolButton::Clear ? "Clear all" : "Fold toolbar"));
        }
        picture(shots, "hover");
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(o.toolbar, &leave);
        CHECK(hint->isHidden());
        // The floating logo is drawn under the toolbar
        CHECK(o.children().indexOf(o.toolTag) < o.children().indexOf(o.toolbar));

        click(o.toolbar, o.toolbar->buttonRect(ToolButton::Eraser).center());
        CHECK(o.tool == Tool::Eraser);
        click(o.toolbar, o.toolbar->buttonRect(ToolButton::Text).center());
        CHECK(o.tool == Tool::Text);

        o.panel->show();
        o.refresh();
        int before = o.quickInk.live.size();
        auto *cream = o.panel->findChild<QAbstractButton *>("theme1");
        auto *grid = o.panel->findChild<QAbstractButton *>("pattern3");
        CHECK(cream && grid);
        cream->click();
        grid->click();
        CHECK(o.style.theme == 1 && o.style.pattern == 3);
        click(o.panel, {5, 5});  // empty part of the panel
        CHECK(o.quickInk.live.size() == before && !o.drawing);
        picture(shots, "panel");
        o.style = BoardStyle();
        o.panel->load(o.style);
        o.panel->hide();
        o.backgroundShown = false;
    }

    Overlay::Unsaved answer = Overlay::Unsaved::Discard;
    QString savePath;
    int questions = 0;

    void fakeDialogs() {
        o.askUnsaved = [this] {
            ++questions;
            return answer;
        };
        o.askSavePath = [this](const QString &) { return savePath; };
    }

    void toolsPanelAndModes(const QString &folder, const QString &shots) {
        o.quickInk = History();
        o.setTool(Tool::Pen);
        key(Qt::Key_T, Qt::ControlModifier);
        CHECK(o.toolPanel->isVisible() && o.toolbar->isVisible());
        o.toolPanel->findChild<QSlider *>("size")->setValue(9);
        o.toolPanel->findChild<QAbstractButton *>("color3")->click();
        o.toolPanel->findChild<QAbstractButton *>("texture2")->click();
        line({600, 100}, {900, 100});
        const Action &drawn = o.quickInk.live.last();
        CHECK(drawn.size == 9 && drawn.color == 3 && drawn.texture == 2);

        key(Qt::Key_N);
        CHECK(o.tool == Tool::Pencil);
        line({600, 160}, {900, 160});
        CHECK(o.quickInk.live.last().texture == 1);  // pencils are grainy
        o.setTool(Tool::Eraser);
        o.toolPanel->findChild<QSlider *>("size")->setValue(3);
        CHECK(o.sizes[int(Tool::Eraser)] == 3 && o.sizes[int(Tool::Pen)] == 9);
        o.setTool(Tool::Brush);
        o.drag({600, 500}, 0.5, {});  // hovering: the logo follows, above
        CHECK(o.toolTag->isVisible() && o.toolTag->geometry().bottom() < 500);
        o.toolPanel->findChild<QAbstractButton *>("color3")->click();  // red
        CHECK(tagHas(QColor("#ef4444")));
        key(Qt::Key_7);  // next colour: green
        CHECK(tagHas(QColor("#22c55e")) && !tagHas(QColor("#ef4444")));
        picture(shots, "tag");
        o.drag(o.toolPanel->geometry().center(), 0.5, {});
        CHECK(o.toolTag->isHidden());  // not over a panel
        o.setTool(Tool::Pencil);
        picture(shots, "tools");
        key(Qt::Key_T, Qt::ControlModifier);
        CHECK(o.toolPanel->isHidden() && o.toolbar->isHidden());
        key(Qt::Key_T, Qt::ControlModifier);

        // Show / hide everything
        o.toggleOverlay();
        CHECK(!o.isVisible());
        o.toggleOverlay();
        CHECK(o.isVisible() && o.isDrawMode() && !o.quickInk.live.isEmpty());

        // Default mode: Cmd+E shows and hides only the background
        CHECK(backgroundAlpha() < 10);
        key(Qt::Key_E, Qt::ControlModifier);
        CHECK(o.isVisible() && qAbs(backgroundAlpha() - 166) <= 1);
        picture(shots, "background");
        key(Qt::Key_E, Qt::ControlModifier);
        CHECK(o.isVisible() && backgroundAlpha() < 10);
        CHECK(o.toolbar->isVisible() && !o.quickInk.live.isEmpty());
        o.toggleOverlay();
        o.toggleSheet();  // global Cmd+E while everything is hidden
        CHECK(o.isVisible() && qAbs(backgroundAlpha() - 166) <= 1);
        o.toggleSheet();

        // Default mode: Save does nothing
        savePath = folder + "/never.inkboard";
        key(Qt::Key_S, Qt::ControlModifier);
        CHECK(!QFile::exists(savePath) && o.bar->isHidden());

        // Cmd+E hides only the board; drawing then goes to the overlay
        o.panel->show();
        o.refresh();
        o.panel->findChild<QAbstractButton *>("mode1")->click();
        CHECK(o.mode == Overlay::Mode::Board);
        o.panel->hide();
        line({600, 300}, {700, 300});
        CHECK(o.boardInk.live.size() == 1);
        picture(shots, "whiteboard");
        key(Qt::Key_E, Qt::ControlModifier);
        CHECK(o.isVisible() && !o.isSheetShown());
        int before = o.quickInk.live.size();
        line({600, 320}, {700, 320});
        CHECK(o.quickInk.live.size() == before + 1 && o.boardInk.live.size() == 1);
        picture(shots, "hidden");
        key(Qt::Key_E, Qt::ControlModifier);
        CHECK(o.isSheetShown() && o.boardInk.live.size() == 1);

        answer = Overlay::Unsaved::Discard;
        o.panel->findChild<QAbstractButton *>("mode0")->click();
        CHECK(o.mode == Overlay::Mode::Quick);
        o.toolPanel->hide();
    }

    void board(const QString &folder, const QString &shots) {
        QString path = folder + "/test.inkboard";
        o.clearDesk();
        o.newBoard();
        CHECK(o.mode == Overlay::Mode::Board);
        CHECK(!QFile::exists(path) && o.sessionPath.isEmpty());  // nothing written
        o.style.pattern = 1;
        o.setTool(Tool::Brush);
        o.color = 8;
        line({600, 300}, {900, 400});
        line({50, 500}, {200, 520});  // outside the frame: temporary
        CHECK(o.boardInk.live.size() == 1);
        CHECK(o.quickInk.live.size() == 1);
        picture(shots, "board");
        o.startResize();
        picture(shots, "resize");
        key(Qt::Key_Return);
        o.snapFrame("right");
        CHECK(qAbs(o.framePart.width() - 0.3) < 0.01);
        o.snapFrame("right");
        CHECK(qAbs(o.framePart.width() - 0.5) < 0.01);
        o.zoomBy(2, o.frame().center());
        CHECK(o.boardView.zoom == 2);

        // Cancel keeps the board open; Save asks where.
        answer = Overlay::Unsaved::Cancel;
        o.endSession();
        CHECK(o.mode == Overlay::Mode::Board && !QFile::exists(path));
        savePath = QString();  // closing the save dialog
        key(Qt::Key_S, Qt::ControlModifier);
        CHECK(!QFile::exists(path));
        savePath = path;
        o.bar->findChild<QPushButton *>("save")->click();
        CHECK(QFile::exists(path) && o.sessionPath == path);
        int asked = questions;
        o.endSession();
        CHECK(questions == asked);  // nothing unsaved, so no question
        CHECK(o.mode == Overlay::Mode::Quick);

        CHECK(o.openPath(path));
        CHECK(!o.boardInk.baked.tiles.isEmpty());
        CHECK(o.boardView.zoom == 2 && qAbs(o.framePart.width() - 0.5) < 0.01);
        line({800, 600}, {900, 600});
        CHECK(o.openPath(path));  // opening the open board keeps the new ink
        CHECK(o.boardInk.live.size() == 1);
        answer = Overlay::Unsaved::Discard;
        o.endSession();
        CHECK(o.mode == Overlay::Mode::Quick);

        zip::Entries entries;
        CHECK(zip::read(path, entries) && entries.contains("manifest.json"));
        QFile file(path);
        CHECK(file.open(QIODevice::ReadWrite));
        file.resize(file.size() / 2);
        file.close();
        CHECK(!zip::read(path, entries));  // damaged files are refused
    }

    void pdfNotes(const QString &folder, const QString &shots) {
        QString path = folder + "/book.pdf";
        {
            QPdfWriter writer(path);
            writer.setPageSize(QPageSize(QPageSize::A4));
            writer.setResolution(72);
            QPainter p(&writer);
            for (int i = 1; i <= 6; ++i) {
                if (i > 1) writer.newPage();
                p.drawText(40, 60, QString("Page %1: gradient descent").arg(i));
            }
        }
        CHECK(o.openPath(path));
        CHECK(o.mode == Overlay::Mode::Pdf && o.pdf.count() == 6);
        CHECK(o.color != 0);  // not white on white
        o.setTool(Tool::Highlighter);
        QPointF at = o.pageTransform(0).map(QPointF(100, 100));
        line(at, at + QPointF(150, 0));
        CHECK(o.page(0).live.size() == 1);
        picture(shots, "pdf");
        o.panel->show();
        o.refresh();
        o.panel->findChild<QAbstractButton *>("view0")->click();
        CHECK(!o.spread);
        o.panel->findChild<QAbstractButton *>("view1")->click();
        CHECK(o.spread);
        picture(shots, "pdfpanel");
        o.panel->hide();
        o.turnPages(1);
        CHECK(o.firstPage == 2);
        o.turnPages(-1);
        o.turnPages(-1);
        CHECK(o.firstPage == 0);
        QString copy = folder + "/book-notes.pdf";
        CHECK(!QFile::exists(copy));  // never written by itself
        CHECK(o.saveTo(copy));
        QPdfDocument saved;
        CHECK(saved.load(copy) == QPdfDocument::Error::None && saved.pageCount() == 6);
        int asked = questions;
        o.endSession();
        CHECK(questions == asked);

        // Notes files from older versions still open.
        History old;
        Action mark;
        mark.points = {{{10, 10}, 1}, {{90, 90}, 1}};
        old.add(mark);
        zip::Entries entries;
        boardfile::putTiles(entries, "pages/0/layers/0/", old.flattened());
        boardfile::putManifest(entries, {{"pdf", path}, {"pages", QJsonArray{0}},
                                         {"fingerprint", PdfPages::fingerprint(path)}});
        CHECK(zip::write(folder + "/older.inknotes", entries));
        CHECK(o.openPath(folder + "/older.inknotes"));
        CHECK(!o.page(0).baked.tiles.isEmpty());
        o.endSession();
    }

    void notebook(const QString &folder, const QString &shots) {
        o.style = BoardStyle();
        o.style.theme = 1;
        o.style.opacity = 30;
        o.chooseMode(Overlay::Mode::Pdf);  // no dialog: blank pages at once
        CHECK(o.mode == Overlay::Mode::Pdf && o.pdf.isBlank() && o.pdf.count() == 2);
        o.turnPages(1);
        CHECK(o.firstPage == 2 && o.pdf.count() == 4);
        o.setTool(Tool::Pen);
        o.color = 3;
        QPointF at = o.pageRect(2).topLeft() + QPointF(60, 60);
        line(at, at + QPointF(200, 120));
        CHECK(o.page(2).live.size() == 1);
        picture(shots, "notebook");

        answer = Overlay::Unsaved::Cancel;
        o.bar->findChild<QPushButton *>("close")->click();
        CHECK(o.mode == Overlay::Mode::Pdf);  // Cancel keeps it

        QString path = folder + "/notebook.pdf";
        CHECK(o.saveTo(path));
        QPdfDocument saved;
        CHECK(saved.load(path) == QPdfDocument::Error::None && saved.pageCount() == 4);
        QImage first = saved.render(0, QSize(595, 842));
        CHECK(qAlpha(first.pixel(3, 3)) == 255);  // solid, whatever the opacity
        CHECK(qAbs(qBlue(first.pixel(3, 3)) - themeColor(1).blue()) < 8);
        if (!shots.isEmpty()) {
            saved.render(2, QSize(595, 842)).save(shots + "/savedpage.png");
        }
        saved.close();
        o.endSession();

        // Writing on a saved notebook and saving over it
        CHECK(o.openPath(path));
        CHECK(!o.pdf.isBlank() && o.pdf.count() == 4);
        o.setTool(Tool::Pen);
        at = o.pageRect(0).topLeft() + QPointF(60, 60);
        line(at, at + QPointF(100, 0));
        CHECK(o.saveTo(path));
        CHECK(o.pageInk.empty() || o.page(0).live.isEmpty());
        CHECK(!o.hasUnsavedInk());
        key(Qt::Key_Z, Qt::ControlModifier);  // nothing left over to undo
        o.endSession();
        CHECK(o.mode == Overlay::Mode::Quick);
        o.style = BoardStyle();
    }
};

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    app.setOrganizationName("InkDeskTest");
    app.setApplicationName("InkDeskTest");
    QSettings().clear();
    QTemporaryDir folder;
    QString shots = argc > 1 ? argv[1] : QString();

    Overlay overlay;
    overlay.setGeometry(0, 0, 1200, 800);
    overlay.show();
    OverlayTest test{overlay};
    test.fakeDialogs();
    test.undoAndBake();
    test.undoAfterMove();
    test.shortcuts();
    test.oldInkStaysSharp();
    test.toolsAndSelection(shots);
    test.toolbarAndPanel(shots);
    test.toolsPanelAndModes(folder.path(), shots);
    test.board(folder.path(), shots);
    test.pdfNotes(folder.path(), shots);
    test.notebook(folder.path(), shots);

    QSettings().clear();
    std::printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
