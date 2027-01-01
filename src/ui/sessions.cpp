// Modes, files (.inkboard, .inknotes), settings.
#include "overlay.h"

#include "../io/board_file.h"
#include "../platform/mac/float_window.h"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QMessageBox>
#include <QPdfWriter>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

// ---------------------------------------------------------------- window

void Overlay::bringToFront() {
    floatAbove(winId());
    activateApp();
    raise();
    activateWindow();
    setFocus();
}

void Overlay::toggleDrawMode() {
    if (!isVisible()) {  // first use, or after hiding: show in draw mode
        pointerMode = false;
        show();
    } else {
        release();
        pointerMode = !pointerMode;
        toolTag->hide();
    }
    deselect();
    floatAbove(winId());
    setClickThrough(winId(), pointerMode);
    if (!pointerMode) {
        bringToFront();
        setTool(tool);
    }
    refresh();
}

// Shown, and on the desktop you are looking at.
bool Overlay::isHere() const { return isVisible() && isOnCurrentDesktop(winId()); }

void Overlay::toggleOverlay() {
    release();
    if (isHere() && !pointerMode) {
        hide();  // nothing is lost: it stays in memory
    } else if (isHere()) {
        toggleDrawMode();  // was letting clicks through: start drawing again
    } else {
        hide();  // if it is on another desktop, showing it again brings it here
        pointerMode = false;
        show();
        floatAbove(winId());
        setClickThrough(winId(), false);
        bringToFront();
        setTool(tool);
    }
}

void Overlay::toggleSheet() {
    if (isVisible() && !isHere()) {
        toggleOverlay();  // first bring it to this desktop, unchanged
        return;
    }
    if (!hasSheet()) {  // Default mode: only the background comes and goes
        if (!isVisible()) {
            backgroundShown = true;
            toggleOverlay();
        } else {
            backgroundShown = !backgroundShown;
            refresh();
        }
        return;
    }
    release();
    deselect();
    editor->hide();
    if (!isVisible()) {
        sheetHidden = false;
        toggleOverlay();
    } else {
        sheetHidden = !sheetHidden;
    }
    cache.clear();
    refresh();
}

void Overlay::toggleTools() {
    bool wasVisible = isHere();
    if (!wasVisible) {
        toggleOverlay();
    }
    bool show = !wasVisible || toolPanel->isHidden() || toolbar->isHidden();
    toolbar->setVisible(show);
    toolPanel->setVisible(show);
    refresh();
}

// Dialogs would open behind the overlay, so it hides while one is open.
void Overlay::withDialog(const std::function<void()> &run) {
    bool shown = isVisible();
    hide();
    activateApp();
    run();
    if (shown) {
        show();
        setClickThrough(winId(), pointerMode);
        bringToFront();
    }
}

void Overlay::warn(const QString &message) {
    withDialog([&] { QMessageBox::warning(nullptr, "InkDesk", message); });
}

// ---------------------------------------------------------------- sessions

bool Overlay::hasUnsavedInk() const {
    bool unsaved = boardInk.dirty;
    for (const auto &entry : pageInk) {
        unsaved = unsaved || entry.second.dirty;
    }
    return unsaved;
}

bool Overlay::mayClose() {
    if (!hasSheet() || !hasUnsavedInk()) {
        return true;
    }
    Unsaved answer = askUnsaved();
    if (answer == Unsaved::Save) {
        save();
        return !hasUnsavedInk();  // still unsaved if you cancelled or it failed
    }
    stayed = answer == Unsaved::Cancel;
    return answer == Unsaved::Discard;
}

QString Overlay::savePathSuggestion() const {
    if (!sessionPath.isEmpty() && !sessionPath.endsWith(".inknotes")) {
        return sessionPath;
    }
    QString now = QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss");
    if (mode == Mode::Board) {
        return settings.folder + "/board-" + now + ".inkboard";
    }
    if (pdf.isBlank()) {
        return settings.folder + "/notes-" + now + ".pdf";
    }
    QFileInfo info(pdfPath);  // beside the PDF, so the original is kept
    QString name = info.completeBaseName();
    if (!name.endsWith("-notes")) {
        name += "-notes";
    }
    return info.path() + "/" + name + ".pdf";
}

void Overlay::save() {
    if (!hasSheet()) {
        return;  // the Default mode is never saved
    }
    release();
    QString path = askSavePath(savePathSuggestion());
    if (!path.isEmpty() && !saveTo(path)) {
        warn("Could not save to " + path);
    }
}

void Overlay::chooseMode(Mode next) {
    if (next == Mode::Quick) {
        endSession();
        if (!hasSheet()) {
            backgroundShown = true;
        }
    } else if (next == Mode::Board && mode != Mode::Board) {
        newBoard();
    } else if (next == Mode::Pdf && mode != Mode::Pdf) {
        newNotebook();
    } else if (sheetHidden) {
        toggleSheet();
    }
    refresh();  // puts the panel's choice back if you cancelled
}

void Overlay::newBoard() {
    endSession();
    if (hasSheet()) {
        return;  // you chose to keep the old one
    }
    mode = Mode::Board;
    sessionPath.clear();  // no file until you choose Save
    boardInk = History();
    boardInk.depth = settings.undoDepth;
    boardView = View();
    setFrame(QRectF(width() * 0.3, 0, width() * 0.7, height()));  // right 70 %
    useVisibleColor();
    sessionChanged = false;
    if (!isHere()) {
        toggleOverlay();
    }
    refresh();
}

void Overlay::newNotebook() {
    endSession();
    if (hasSheet()) {
        return;  // you chose to keep the old one
    }
    pdf.openBlank();  // only in memory until you choose Save
    mode = Mode::Pdf;
    sessionPath.clear();
    pdfPath.clear();
    pageInk.clear();
    pdfView = View();
    firstPage = 0;
    spread = true;
    if (style.pattern == 0) {
        style.pattern = 2;  // ruled lines
        panel->load(style);
    }
    fitFrameToSpread();
    useVisibleColor();
    sessionChanged = false;
    if (!isHere()) {
        toggleOverlay();
    }
    refresh();
}

void Overlay::openSession() {
    QString path;
    withDialog([&] {
        path = QFileDialog::getOpenFileName(nullptr, "Open", settings.folder,
                                            "Boards, notes and PDFs (*.inkboard *.inknotes *.pdf)");
    });
    if (!path.isEmpty() && openPath(path) && !isHere()) {
        toggleOverlay();
    }
}

bool Overlay::openPath(const QString &path) {
    // Already open: reading it again would bring back the older saved copy.
    QFileInfo wanted(path);
    if (hasSheet() && ((!sessionPath.isEmpty() && wanted == QFileInfo(sessionPath)) ||
                       (mode == Mode::Pdf && wanted == QFileInfo(pdfPath)))) {
        sheetHidden = false;
        refresh();
        return true;
    }
    bool ok = false;
    stayed = false;
    if (path.endsWith(".pdf", Qt::CaseInsensitive)) {
        ok = loadPdf(path, {});
    } else if (path.endsWith(".inknotes")) {  // notes from older versions
        zip::Entries entries;
        QJsonObject manifest;
        if (zip::read(path, entries) && boardfile::getManifest(entries, manifest)) {
            QString pdfFile = manifest["pdf"].toString();
            if (!QFileInfo::exists(pdfFile)) {  // moved along with the notes?
                pdfFile = wanted.path() + "/" + QFileInfo(pdfFile).fileName();
            }
            ok = loadPdf(pdfFile, path);
        }
    } else {
        ok = loadBoard(path);
    }
    if (ok) {
        addRecent(path);
        useVisibleColor();
    } else if (!stayed) {
        warn("Could not open " + wanted.fileName() +
             ". The file is missing, damaged or not supported.");
    }
    refresh();
    return ok;
}

static QJsonArray rectToJson(const QRectF &r) {
    return {r.x(), r.y(), r.width(), r.height()};
}

static QRectF rectFromJson(const QJsonValue &value) {
    QJsonArray a = value.toArray();
    QRectF r(a.at(0).toDouble(), a.at(1).toDouble(), a.at(2).toDouble(1),
             a.at(3).toDouble(1));
    // Never accept a frame that is off screen or too small to use.
    r &= QRectF(0, 0, 1, 1);
    return r.width() < 0.1 || r.height() < 0.1 ? QRectF(0, 0, 1, 1) : r;
}

bool Overlay::loadBoard(const QString &path) {
    zip::Entries entries;
    QJsonObject manifest;
    TileMap tiles;
    if (!zip::read(path, entries) || !boardfile::getManifest(entries, manifest) ||
        !boardfile::getTiles(entries, "layers/0/", tiles)) {
        return false;
    }
    endSession();
    if (hasSheet()) {
        return false;
    }
    mode = Mode::Board;
    sessionPath = path;
    boardInk = History();
    boardInk.depth = settings.undoDepth;
    boardInk.baked = tiles;
    framePart = rectFromJson(manifest["frame"]);
    boardView.zoom = qBound(0.2, manifest["zoom"].toDouble(1), 6.0);
    boardView.offset = QPointF(manifest["x"].toDouble(), manifest["y"].toDouble());
    style.theme = qBound(0, manifest["theme"].toInt(style.theme), 4);
    style.opacity = qBound(10, manifest["opacity"].toInt(style.opacity), 100);
    style.spacing = qBound(15, manifest["spacing"].toInt(style.spacing), 80);
    style.pattern = qBound(0, manifest["pattern"].toInt(style.pattern), 4);
    panel->load(style);
    panel->hide();
    sessionChanged = false;
    return true;
}

bool Overlay::loadPdf(const QString &path, const QString &notes) {
    // Check the file and its notes before closing the current session.
    {
        PdfPages probe;
        if (!probe.open(path)) {
            return false;
        }
    }
    zip::Entries entries;
    QJsonObject manifest;
    bool hasNotes = !notes.isEmpty() && QFileInfo::exists(notes);
    if (hasNotes && (!zip::read(notes, entries) ||
                     !boardfile::getManifest(entries, manifest))) {
        return false;  // do not open, or saving would overwrite the notes
    }
    endSession();
    if (mode != Mode::Quick || !pdf.open(path)) {
        return false;
    }
    pageInk.clear();
    for (const QJsonValue &value : manifest["pages"].toArray()) {
        int index = value.toInt(-1);
        TileMap tiles;
        if (!boardfile::getTiles(entries, QString("pages/%1/layers/0/").arg(index), tiles)) {
            pdf.close();
            pageInk.clear();
            return false;
        }
        if (index >= 0) {
            page(index).baked = tiles;
        }
    }
    mode = Mode::Pdf;
    pdfPath = path;
    sessionPath = hasNotes ? notes : QString();
    pdfView = View();
    spread = manifest["spread"].toBool(true);
    firstPage = qBound(0, manifest["page"].toInt(), pdf.count() - 1);
    if (hasNotes) {
        framePart = rectFromJson(manifest["frame"]);
        pdfView.zoom = qBound(0.2, manifest["zoom"].toDouble(1), 6.0);
    } else {
        fitFrameToSpread();
    }
    sessionChanged = false;
    if (hasNotes && manifest["fingerprint"].toString() != PdfPages::fingerprint(path)) {
        warn("This PDF changed since your notes were made. They may not line up.");
    }
    return true;
}

// Each page becomes one solid picture: paper, then ink. Any PDF app can show it.
bool Overlay::exportPdf(const QString &path) {
    int pages = pdf.count();
    if (pdf.isBlank()) {  // stop after the last page with something on it
        pages = 2;
        for (const auto &entry : pageInk) {
            if (!entry.second.isEmpty()) {
                pages = qMax(pages, (entry.first / 2 + 1) * 2);
            }
        }
    }
    const qreal scale = pdf.isBlank() ? 3 : 2;  // pixels per point

    QSaveFile file(path);  // the old file is replaced only if all goes well
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    {
        QPdfWriter writer(&file);
        writer.setResolution(int(72 * scale));
        writer.setPageMargins(QMarginsF());
        QPainter out;
        for (int i = 0; i < pages; ++i) {
            QSizeF points = pdf.size(i);
            writer.setPageSize(QPageSize(points, QPageSize::Point, {},
                                         QPageSize::ExactMatch));
            if (i == 0 ? !out.begin(&writer) : !writer.newPage()) {
                return false;
            }
            QSize pixels = (points * scale).toSize();

            QImage sheet(pixels, QImage::Format_RGB32);
            sheet.fill(pdf.isBlank() ? themeColor(style.theme) : QColor(Qt::white));
            QPainter paper(&sheet);
            if (pdf.isBlank()) {
                drawPattern(paper, sheet.rect(), {}, style.spacing * scale, scale, style);
            } else {
                paper.drawImage(0, 0, pdf.image(i, pixels.width()));
            }
            auto found = pageInk.find(i);
            if (found != pageInk.end()) {
                // Ink on its own layer, so the eraser does not rub out the paper.
                QImage ink(pixels, QImage::Format_ARGB32_Premultiplied);
                ink.fill(Qt::transparent);
                QPainter pen(&ink);
                pen.scale(scale, scale);
                found->second.baked.draw(pen, QRectF(QPointF(), points));
                for (const Action &action : found->second.old) {
                    drawAction(pen, action);
                }
                for (const Action &action : found->second.live) {
                    drawAction(pen, action);
                }
                pen.end();
                paper.drawImage(0, 0, ink);
            }
            paper.end();
            out.setRenderHint(QPainter::LosslessImageRendering);
            out.drawImage(0, 0, sheet);
        }
        out.end();
    }
    return file.commit();
}

bool Overlay::saveTo(const QString &path) {
    if (!hasSheet()) {
        return false;
    }
    QString suffix = mode == Mode::Pdf ? ".pdf" : ".inkboard";
    QString file = path.endsWith(suffix, Qt::CaseInsensitive) ? path : path + suffix;
    if (mode == Mode::Pdf) {
        if (!exportPdf(file)) {
            return false;
        }
        // Saved over the PDF that is open: the ink is part of its pages now,
        // so read it again and drop our copy of the strokes.
        if (!pdf.isBlank() && QFileInfo(file) == QFileInfo(pdfPath)) {
            deselect();
            editor->hide();
            textTarget = {};
            forgetSessionUndo();
            pageInk.clear();
            cache.clear();
            pdf.open(file);
        }
    } else {
        zip::Entries entries;
        QJsonObject manifest{{"frame", rectToJson(framePart)}};
        manifest["zoom"] = boardView.zoom;
        manifest["x"] = boardView.offset.x();
        manifest["y"] = boardView.offset.y();
        manifest["theme"] = style.theme;
        manifest["opacity"] = style.opacity;
        manifest["spacing"] = style.spacing;
        manifest["pattern"] = style.pattern;
        boardfile::putTiles(entries, "layers/0/", boardInk.flattened());
        boardfile::putManifest(entries, manifest);
        if (!zip::write(file, entries)) {
            return false;
        }
    }
    sessionPath = file;
    addRecent(file);
    sessionChanged = false;
    boardInk.dirty = false;
    for (auto &entry : pageInk) {
        entry.second.dirty = false;
    }
    refresh();
    return true;
}

// Removes the undo steps of the board or pages. Quick ink keeps its own.
void Overlay::forgetSessionUndo() {
    for (auto *order : {&undoOrder, &redoOrder}) {
        for (int i = order->size() - 1; i >= 0; --i) {
            (*order)[i].removeIf([this](History *h) { return h != &quickInk; });
            if ((*order)[i].isEmpty()) {
                order->removeAt(i);
            }
        }
    }
}

// Forgets the session's surfaces. Quick ink and its undo steps stay.
void Overlay::leaveSession() {
    deselect();
    drawing = false;
    editor->hide();
    forgetSessionUndo();
    mode = Mode::Quick;
    sheetHidden = false;
    sessionPath.clear();
    pdfPath.clear();
    cache.clear();
    boardInk = History();
    pageInk.clear();
    pdf.close();
    framePart = QRectF(0, 0, 1, 1);
}

void Overlay::endSession() {
    if (!hasSheet() || !mayClose()) {
        return;
    }
    leaveSession();
    refresh();
}

void Overlay::turnPages(int direction) {
    if (!isSheetShown() || mode != Mode::Pdf) {
        return;
    }
    int step = spread ? 2 : 1;
    int next = firstPage + direction * step;
    // Turning past the end of a notebook gives you two more pages.
    if (next < 0 || (next >= pdf.count() && !pdf.isBlank())) {
        return;
    }
    if (next >= pdf.count()) {
        pdf.addSpread();
    }
    release();
    deselect();
    firstPage = next;
    pdfView = View();
    sessionChanged = true;
    cache.clear();  // drop the old pages' layers to save memory
    pdf.keepOnly(firstPage - step, firstPage + 2 * step - 1);
    refresh();
    // Draw the neighbouring pages in advance, after this turn has appeared.
    QTimer::singleShot(50, this, [this, step] {
        if (mode != Mode::Pdf || pdf.isBlank()) {
            return;
        }
        for (int i = firstPage - step; i < firstPage + 2 * step; ++i) {
            if (i >= 0 && i < pdf.count()) {
                QRectF r = pageTransform(firstPage).mapRect(QRectF(QPointF(), pdf.size(i)));
                pdf.image(i, int(r.width() * devicePixelRatioF()));
            }
        }
    });
}

void Overlay::quit() {
    release();
    if (mayClose()) {
        qApp->quit();
    }
}

// ---------------------------------------------------------------- settings

QStringList Overlay::recentFiles() const {
    return QSettings().value("recent").toStringList();
}

void Overlay::clearRecent() { QSettings().remove("recent"); }

void Overlay::addRecent(const QString &path) {
    QStringList recent = recentFiles();
    recent.removeAll(path);
    recent.prepend(path);
    QSettings().setValue("recent", recent.mid(0, 8));
}

void Overlay::loadSettings() {
    QSettings s;
    style.theme = qBound(0, s.value("theme", 3).toInt(), 4);
    style.opacity = qBound(10, s.value("opacity", 65).toInt(), 100);
    style.spacing = qBound(15, s.value("spacing", 35).toInt(), 80);
    style.pattern = qBound(0, s.value("pattern", 0).toInt(), 4);
    settings.undoDepth = qBound(1, s.value("undoDepth", 30).toInt(), 100);
    settings.folder = s.value("folder",
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/InkDesk")
        .toString();
    settings.smoothing = qBound(0, s.value("smoothing", 1).toInt(), 2);
    settings.verticalToolbar = s.value("vertical", false).toBool();
    settings.showKey = s.value("showKey", settings.showKey).toString();
    settings.sheetKey = s.value("sheetKey", settings.sheetKey).toString();
    for (int i = 0; i < toolCount; ++i) {
        sizes[i] = qBound(1.0, s.value(QString("size%1").arg(i), sizes[i]).toDouble(), maxSize);
        textures[i] = qBound(0, s.value(QString("texture%1").arg(i), textures[i]).toInt(),
                             textureCount - 1);
    }
    panel->load(style);
    panel->hide();
}

void Overlay::saveSettings() {
    QSettings s;
    s.setValue("theme", style.theme);
    s.setValue("opacity", style.opacity);
    s.setValue("spacing", style.spacing);
    s.setValue("pattern", style.pattern);
    s.setValue("undoDepth", settings.undoDepth);
    s.setValue("folder", settings.folder);
    s.setValue("smoothing", settings.smoothing);
    s.setValue("vertical", settings.verticalToolbar);
    s.setValue("showKey", settings.showKey);
    s.setValue("sheetKey", settings.sheetKey);
    for (int i = 0; i < toolCount; ++i) {
        s.setValue(QString("size%1").arg(i), sizes[i]);
        s.setValue(QString("texture%1").arg(i), textures[i]);
    }
}

void Overlay::applySettings() {
    quickInk.depth = boardInk.depth = settings.undoDepth;
    toolbar->setVertical(settings.verticalToolbar);
}

void Overlay::showSettings() {
    bool shown = isVisible();
    hide();
    activateApp();
    const AppSettings before = settings;
    // Off while the window is open, so you can type the current shortcuts.
    if (useHotkeys) {
        useHotkeys({}, {});
    }
    bool accepted = editSettings(settings);
    bool refused = shortcutsClash(settings.showKey, settings.sheetKey) || !applyHotkeys();
    if (refused) {
        settings.showKey = before.showKey;
        settings.sheetKey = before.sheetKey;
        applyHotkeys();
    }
    if (accepted) {
        saveSettings();
        applySettings();
    }
    if (shown) {
        show();
        bringToFront();
    }
    if (refused) {
        warn("Those shortcuts cannot be used, so the old ones are kept. Use a letter, "
             "digit, F key or Space with Cmd, Option or Control, and pick two "
             "different ones that InkDesk does not already use.");
    }
}

bool Overlay::applyHotkeys() {
    return !useHotkeys || useHotkeys(settings.showKey, settings.sheetKey);
}

void Overlay::resetToOriginal() {
    style = BoardStyle();
    settings.verticalToolbar = false;
    settings.showKey = AppSettings().showKey;
    settings.sheetKey = AppSettings().sheetKey;
    applyHotkeys();
    framePart = QRectF(0, 0, 1, 1);
    quickView = boardView = pdfView = View();
    toolbar->move(16, 16);
    toolbar->show();
    toolPanel->hide();
    backgroundShown = false;
    panel->load(style);
    panel->hide();
    saveSettings();
    applySettings();
    refresh();
}
