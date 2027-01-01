// Starts the app: menu bar icon, global shortcuts, and the overlay window.
#include "../platform/mac/float_window.h"
#include "../ui/overlay.h"
#include "hotkeys.h"

#include <QApplication>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>
#include <QSystemTrayIcon>

// The pen icon for the menu bar.
static QIcon menuBarIcon() {
    QPixmap pixmap(44, 44);  // 22 points at Retina sharpness
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.scale(1.1, 1.1);
    drawToolIcon(p, Tool::Pen, Qt::black);
    p.end();
    pixmap.setDevicePixelRatio(2);

    QIcon icon(pixmap);
    icon.setIsMask(true);  // macOS recolours it for light and dark menu bars
    return icon;
}

// The shortcuts set here are labels; the keys are handled by the window
// and by hotkeys.cpp.
static QAction *item(QMenu &menu, const QString &text, const QString &keys,
                     std::function<void()> run) {
    QAction *action = menu.addAction(text);
    if (!keys.isEmpty()) {
        action->setShortcut(QKeySequence(keys));
    }
    QObject::connect(action, &QAction::triggered, action, [run] { run(); });
    return action;
}

static void buildMenu(QMenu &menu, Overlay &o) {
    QAction *draw = item(menu, "Enable Draw Mode", o.showKey(), [&] { o.toggleOverlay(); });
    item(menu, "Show / Hide Tools", "Ctrl+T", [&] { o.toggleTools(); });
    QAction *board = item(menu, "Show Background", o.sheetKey(), [&] { o.toggleSheet(); });
    item(menu, "Clear desk", "Ctrl+K", [&] { o.clearDesk(); });
    menu.addSeparator();
    item(menu, "New Whiteboard", "Ctrl+N", [&] { o.newBoard(); });
    item(menu, "Open… (board, notes or PDF)", "Ctrl+O", [&] { o.openSession(); });
    QMenu *recent = menu.addMenu("Open Recent");
    item(menu, "Save…", "Ctrl+S", [&] { o.save(); });
    item(menu, "Close Whiteboard / PDF", "Ctrl+W", [&] { o.endSession(); });
    menu.addSeparator();
    item(menu, "Reset to original", "", [&] { o.resetToOriginal(); });
    item(menu, "Settings", "Ctrl+,", [&] { o.showSettings(); });
    menu.addSeparator();
    item(menu, "About InkDesk", "", [] {
        activateApp();
        QMessageBox::about(nullptr, "InkDesk", "InkDesk: draw on your screen,\n"
                           "keep whiteboards, take notes on PDFs.");
    });
    item(menu, "Quit", "Ctrl+Q", [&] { o.quit(); });

    // Refresh the wording and the recent list each time the menu opens.
    QObject::connect(&menu, &QMenu::aboutToShow, &menu, [&o, draw, board, recent] {
        draw->setShortcut(QKeySequence(o.showKey()));
        board->setShortcut(QKeySequence(o.sheetKey()));
        draw->setText(o.isDrawMode() && o.isHere() ? "Disable Draw Mode"
                                                      : "Enable Draw Mode");
        if (!o.hasSheet()) {
            board->setText(o.isHere() && o.isBackgroundShown() ? "Hide Background"
                                                                  : "Show Background");
        } else {
            board->setText(o.isSheetShown() ? "Hide Whiteboard / PDF"
                                            : "Show Whiteboard / PDF");
        }
        recent->clear();
        for (const QString &path : o.recentFiles()) {
            item(*recent, QFileInfo(path).fileName(), "", [&o, path] {
                if (o.openPath(path) && !o.isHere()) {
                    o.toggleOverlay();
                }
            });
        }
        recent->addSeparator();
        item(*recent, "Clear Menu", "", [&o] { o.clearRecent(); });
    });
}

int main(int argc, char *argv[]) {
    // Stops Qt from turning the program into a normal Dock app.
    qputenv("QT_MAC_DISABLE_FOREGROUND_APPLICATION_TRANSFORM", "1");

    QApplication app(argc, argv);
    app.setOrganizationName("InkDesk");
    app.setApplicationName("InkDesk");
    app.setQuitOnLastWindowClosed(false);  // it lives in the menu bar
    becomeMenuBarApp();

    Overlay overlay;  // stays hidden until you ask for it

    QMenu menu;
    buildMenu(menu, overlay);
    QSystemTrayIcon tray(menuBarIcon());
    tray.setContextMenu(&menu);
    tray.show();

    setHotkeyActions([&] { overlay.toggleOverlay(); },
                     [&] { overlay.toggleSheet(); });
    overlay.useHotkeys = setHotkeys;
    if (!overlay.applyHotkeys()) {
        qWarning("Could not register the global shortcuts.");
    }
    return app.exec();
}
