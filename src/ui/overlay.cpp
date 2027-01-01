// The window itself: painting, pen/mouse input and keys.
#include "overlay.h"

#include "../platform/mac/float_window.h"

#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QFileDialog>
#include <QMessageBox>
#include <QMimeData>
#include <QNativeGestureEvent>
#include <QPainterPath>
#include <QScreen>
#include <QSettings>
#include <QTabletEvent>
#include <QWheelEvent>

namespace {
const char *clipboardMarker = "inkdesk:object";
}

Overlay::Overlay() {
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setTabletTracking(true);  // so the tool logo follows a hovering pen
    setGeometry(QGuiApplication::primaryScreen()->availableGeometry());
    clock.start();
    for (int i = 0; i < toolCount; ++i) {
        sizes[i] = 4;
        textures[i] = Tool(i) == Tool::Pencil ? 1 : 0;
    }

    toolbar = new Toolbar(
        this, [this](ToolButton b) { toolbarClicked(b); },
        [this] {
            int level = qMin(4, int(sizes[int(tool)] - 1) / 3);
            return Toolbar::State{brushTool, shapeTool, tool, color, level};
        });
    toolbar->move(16, 16);

    panel = new BoardPanel(
        this, style,
        [this] {
            sessionChanged = true;
            if (!hasSheet()) {
                backgroundShown = true;  // so you can see what you changed
            }
            saveSettings();
            refresh();
        },
        [this] { startResize(); },
        [this] {
            spread = !spread;
            pdfView = View();
            firstPage -= spread ? firstPage % 2 : 0;
            refresh();
        },
        [this] {
            fitFrameToSpread();
            refresh();
        },
        [this](int next) { chooseMode(Mode(next)); });
    panel->hide();

    toolPanel = new ToolPanel(
        this,
        [this](int size) {
            sizes[int(tool)] = size;
            saveSettings();
            updateCursor();
            refresh();
        },
        [this](int next) {
            color = next;
            updateCursor();
            refresh();
        },
        [this](int texture) {
            textures[int(tool)] = texture;
            saveSettings();
            refresh();
        });
    toolPanel->hide();
    badge = new ModeBadge(this, [this] {
        panel->setVisible(!panel->isVisible());
        refresh();
    });
    toolTag = new ToolTag(this);
    toolTag->stackUnder(toolbar);  // the logo slides under the toolbar and panels

    bar = new SessionBar(this, [this] { turnPages(-1); }, [this] { turnPages(1); },
                         [this] { save(); }, [this] { endSession(); });
    bar->hide();

    editor = new QLineEdit(this);
    editor->setStyleSheet("background:rgba(255,255,255,230); color:#111; font-size:18px;");
    editor->hide();
    connect(editor, &QLineEdit::returnPressed, this, [this] { finishText(true); });

    // The timers only run when there is something to do, so idle CPU stays low.
    fadeTimer.setInterval(33);
    connect(&fadeTimer, &QTimer::timeout, this, [this] {
        qint64 now = clock.elapsed();
        for (int i = fading.size() - 1; i >= 0; --i) {
            qint64 life = fading[i].action.tool == Tool::Laser ? 2000 : 3000;
            if (now - fading[i].born > life && !(drawing && i == fading.size() - 1)) {
                fading.removeAt(i);
            }
        }
        if (fading.isEmpty()) {
            fadeTimer.stop();
        }
        update();
    });

    // Once panning or zooming stops, draw everything sharply again.
    settleTimer.setInterval(150);
    settleTimer.setSingleShot(true);
    connect(&settleTimer, &QTimer::timeout, this, [this] { update(); });

    askUnsaved = [this] {
        auto answer = QMessageBox::Cancel;
        withDialog([&] {
            answer = QMessageBox::question(
                nullptr, "InkDesk", "Save your work before closing it?",
                QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
                QMessageBox::Save);
        });
        return answer == QMessageBox::Save      ? Unsaved::Save
               : answer == QMessageBox::Discard ? Unsaved::Discard
                                                : Unsaved::Cancel;
    };
    askSavePath = [this](const QString &suggestion) {
        QString path;
        withDialog([&] {
            QDir().mkpath(QFileInfo(suggestion).path());
            path = QFileDialog::getSaveFileName(
                nullptr, "Save", suggestion,
                mode == Mode::Pdf ? "PDF (*.pdf)" : "Whiteboard (*.inkboard)");
        });
        return path;
    };

    loadSettings();
    applySettings();
}

// ---------------------------------------------------------------- geometry

QRectF Overlay::frame() const {
    // A hidden board, or Default mode with no background: the whole screen.
    if (sheetHidden || (!hasSheet() && !backgroundShown && !resizing)) {
        return rect();
    }
    return QRectF(framePart.x() * width(), framePart.y() * height(),
                  framePart.width() * width(), framePart.height() * height());
}

void Overlay::setFrame(const QRectF &r) {
    QRectF limited = r.normalized() & QRectF(rect());
    if (limited.width() < 120 || limited.height() < 120) {
        return;
    }
    framePart = QRectF(limited.x() / width(), limited.y() / height(),
                       limited.width() / width(), limited.height() / height());
    sessionChanged = true;
}

QTransform Overlay::viewTransform(const View &view, QPointF origin) const {
    QTransform t;
    t.translate(origin.x() + view.offset.x(), origin.y() + view.offset.y());
    t.scale(view.zoom, view.zoom);
    return t;
}

QVector<int> Overlay::visiblePages() const {
    QVector<int> pages{firstPage};
    if (spread && firstPage + 1 < pdf.count()) {
        pages.append(firstPage + 1);
    }
    return pages;
}

// Pages sit side by side, fitted into the frame, then zoomed and panned.
QTransform Overlay::pageTransform(int index) const {
    qreal total = 0, tallest = 1, left = 0;
    for (int i : visiblePages()) {
        if (i < index) {
            left += pdf.size(i).width();
        }
        total += pdf.size(i).width();
        tallest = qMax(tallest, pdf.size(i).height());
    }
    QRectF f = frame();
    qreal fit = qMin((f.width() - 24) / qMax(total, 1.0), (f.height() - 24) / tallest);
    qreal zoom = fit * pdfView.zoom;
    QPointF origin = f.center() + pdfView.offset -
                     QPointF(total * zoom / 2, tallest * zoom / 2);
    QTransform t;
    t.translate(origin.x() + left * zoom, origin.y());
    t.scale(zoom, zoom);
    return t;
}

QRectF Overlay::pageRect(int index) const {
    return pageTransform(index).mapRect(QRectF(QPointF(), pdf.size(index)));
}

History &Overlay::page(int index) {
    History &history = pageInk[index];
    history.depth = settings.undoDepth;
    return history;
}

Overlay::Target Overlay::targetAt(QPointF screen) {
    if (!isSheetShown() || !frame().contains(screen)) {
        return {&quickInk, viewTransform(quickView, {})};
    }
    if (mode == Mode::Board) {
        return {&boardInk, viewTransform(boardView, frame().topLeft())};
    }
    // The page under the pen, or the nearest one.
    int best = firstPage;
    qreal bestDistance = 1e18;
    for (int i : visiblePages()) {
        QRectF r = pageTransform(i).mapRect(QRectF(QPointF(), pdf.size(i)));
        qreal dx = qMax(0.0, qMax(r.left() - screen.x(), screen.x() - r.right()));
        if (dx < bestDistance) {
            bestDistance = dx;
            best = i;
        }
    }
    return {&page(best), pageTransform(best)};
}

Overlay::View &Overlay::viewAt(QPointF screen) {
    if (!isSheetShown() || !frame().contains(screen)) {
        return quickView;
    }
    return mode == Mode::Board ? boardView : pdfView;
}

QVector<History *> Overlay::surfaces() {
    QVector<History *> all{&quickInk};
    if (!isSheetShown()) {
        return all;
    }
    if (mode == Mode::Board) {
        all.append(&boardInk);
    } else {
        for (int i : visiblePages()) {
            all.append(&page(i));
        }
    }
    return all;
}

// ---------------------------------------------------------------- painting

void Overlay::refresh() {
    QRectF f = frame();
    badge->move(int(f.right()) - badge->width() - 10, int(f.top()) + 10);
    panel->adjustSize();
    panel->move(qMax(0, badge->x() + badge->width() - panel->width()),
                badge->y() + badge->height() + 6);
    panel->setMode(int(mode), spread);
    panel->adjustSize();
    badge->setMode(isSheetShown() ? int(mode) : 0);
    badge->setVisible(!resizing);
    toolPanel->load(tool, sizes[int(tool)], color, textures[int(tool)]);
    toolPanel->adjustSize();
    // Beside the toolbar: under it, or to its right when it stands upright.
    QPoint beside = settings.verticalToolbar
                        ? toolbar->pos() + QPoint(toolbar->width() + 8, 0)
                        : toolbar->pos() + QPoint(0, toolbar->height() + 8);
    toolPanel->move(qBound(0, beside.x(), qMax(0, width() - toolPanel->width())),
                    qBound(0, beside.y(), qMax(0, height() - toolPanel->height())));
    if (!isSheetShown() || resizing) {
        bar->hide();
    } else {
        bool saved = !sessionPath.isEmpty() && !sessionChanged && !hasUnsavedInk();
        bool book = mode == Mode::Pdf && !pdf.isBlank();
        QString name = QFileInfo(book ? pdfPath : sessionPath).fileName();
        if (name.isEmpty()) {
            name = "Untitled";
        }
        if (mode == Mode::Pdf) {
            QVector<int> pages = visiblePages();
            QString range = QString::number(pages.first() + 1);
            if (pages.size() > 1) {
                range += "–" + QString::number(pages.last() + 1);
            }
            name += QString(" · pages %1 of %2").arg(range).arg(pdf.count());
        }
        qreal zoom = mode == Mode::Pdf ? pdfView.zoom : boardView.zoom;
        bar->setText(QString("%1 · %2% · %3")
                         .arg(name)
                         .arg(qRound(zoom * 100))
                         .arg(saved ? "Saved ✓" : "Not saved yet"),
                     mode == Mode::Pdf);
        bar->move(int(f.center().x()) - bar->width() / 2,
                  int(f.bottom()) - bar->height() - 12);
        bar->setVisible(!drawing);  // out of the way while you draw
    }
    toolbar->update();
    update();
}

void Overlay::paintBackground(QPainter &p, const QRectF &area) {
    if (!isSheetShown()) {
        // All but invisible. Not fully: macOS may pass clicks through that.
        p.fillRect(rect(), QColor(30, 41, 59, 3));
        if (hasSheet() || !backgroundShown) {
            return;
        }
    }
    qreal opacity = style.opacity / 100.0;
    if (isSheetShown() && mode == Mode::Pdf) {
        p.fillRect(area, QColor(17, 17, 17, qRound(235 * opacity)));  // around pages
        return;
    }
    QColor base = themeColor(style.theme);
    base.setAlphaF(opacity);
    p.fillRect(area, base);
    const View &view = isSheetShown() ? boardView : quickView;
    drawPattern(p, area, view.offset, style.spacing * view.zoom, 1, style);
}

// Each surface is drawn on its own see-through layer, so erasing only
// removes that surface's ink. Finished ink is cached; only the stroke in
// progress is drawn again on every frame.
void Overlay::paintSurface(QPainter &p, const History &history,
                           const QTransform &toScreen, const QRectF &clip) {
    bool active = drawing && target.history == &history;
    bool dragged = (moving || sizing) && selectedHistory == &history;
    if (!active && !dragged && history.isEmpty()) {
        return;
    }
    Cached &saved = cache[&history];
    quint64 hidden = dragged ? selected.id : 0;
    qreal ratio = devicePixelRatioF();

    // While the view is moving, stretch the last picture instead of redrawing
    // every stroke. It is briefly soft, then settleTimer redraws it.
    if (settleTimer.isActive() && !saved.image.isNull() && saved.toScreen != toScreen &&
        saved.revision == history.revision && saved.hidden == hidden && saved.clip == clip) {
        p.save();
        p.setClipRect(clip, Qt::IntersectClip);
        p.setTransform(saved.toScreen.inverted() * toScreen, true);
        p.drawImage(clip.topLeft(), saved.image);
        p.restore();
        return;
    }

    bool startAgain = saved.image.isNull() || saved.rewritten != history.rewritten ||
                      saved.hidden != hidden || saved.toScreen != toScreen ||
                      saved.clip != clip;
    if (startAgain) {
        saved = {history.revision, history.rewritten, 0, hidden, toScreen, clip,
                 QImage((clip.size() * ratio).toSize(),
                        QImage::Format_ARGB32_Premultiplied)};
        if (saved.image.isNull()) {
            return;
        }
        saved.image.setDevicePixelRatio(ratio);
        saved.image.fill(Qt::transparent);
    }
    if (startAgain || saved.revision != history.revision) {
        QPainter q(&saved.image);
        q.setRenderHint(QPainter::SmoothPixmapTransform);
        q.translate(-clip.topLeft());
        q.setTransform(toScreen, true);
        QRectF visible = toScreen.inverted().mapRect(clip);
        if (startAgain) {
            history.baked.draw(q, visible);
        }
        // Old actions first, then live ones, skipping those already drawn.
        int total = history.old.size() + history.live.size();
        for (int i = saved.drawn; i < total; ++i) {
            const Action &action = i < history.old.size()
                                       ? history.old[i]
                                       : history.live[i - history.old.size()];
            if (action.id != hidden && actionBounds(action).intersects(visible)) {
                drawAction(q, action);
            }
        }
        saved.drawn = total;
        saved.revision = history.revision;
    }

    auto drawOnTop = [&](QPainter &q) {
        q.save();
        q.setTransform(toScreen, true);
        if (active) {
            drawAction(q, current);
        }
        if (dragged) {
            drawAction(q, selected);
        }
        q.restore();
    };

    if (active && current.tool == Tool::Eraser) {
        QImage erased = saved.image;  // erase from a copy, not the cache
        QPainter q(&erased);
        q.translate(-clip.topLeft());
        drawOnTop(q);
        q.end();
        p.drawImage(clip.topLeft(), erased);
        return;
    }
    p.drawImage(clip.topLeft(), saved.image);
    p.save();
    p.setClipRect(clip, Qt::IntersectClip);
    drawOnTop(p);
    p.restore();
}

void Overlay::paintPages(QPainter &p) {
    for (int i : visiblePages()) {
        QRectF r = pageRect(i);
        p.save();
        p.setOpacity(style.opacity / 100.0);  // see what is behind
        if (pdf.isBlank()) {
            qreal unit = pageTransform(i).m11();
            p.fillRect(r, themeColor(style.theme));
            drawPattern(p, r, {}, style.spacing * unit, unit, style);
            p.setPen(QColor(128, 128, 128));  // the fold between the pages
            p.drawRect(r);
        } else {
            p.drawImage(r, pdf.image(i, int(r.width() * devicePixelRatioF())));
        }
        p.restore();
    }
}

void Overlay::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QRectF f = frame();

    paintBackground(p, f);
    if (isSheetShown() && mode == Mode::Board) {
        paintSurface(p, boardInk, viewTransform(boardView, f.topLeft()), f);
    } else if (isSheetShown()) {
        p.save();
        p.setClipRect(f);
        paintPages(p);
        for (int i : visiblePages()) {
            p.save();
            p.setClipRect(pageRect(i), Qt::IntersectClip);  // as it will be saved
            paintSurface(p, page(i), pageTransform(i), f);
            p.restore();
        }
        p.restore();
    }
    // Quick ink sits on top. In a session it is kept outside the frame.
    p.save();
    if (isSheetShown()) {
        p.setClipRegion(QRegion(rect()) - QRegion(f.toRect()));
    }
    paintSurface(p, quickInk, viewTransform(quickView, {}), QRectF(rect()));
    p.restore();

    p.setRenderHint(QPainter::Antialiasing);
    qint64 now = clock.elapsed();
    for (const Fading &item : fading) {
        qint64 age = now - item.born;
        bool laser = item.action.tool == Tool::Laser;
        qreal opacity = laser ? (2000 - age) / 700.0 : qMin(1.0, (3000 - age) / 1000.0);
        p.setOpacity(qBound(0.0, opacity, 1.0));  // solid first, then fades
        Action shown = item.action;
        if (laser) {
            shown.color = 3;  // always red
        }
        drawAction(p, shown);
    }
    p.setOpacity(1);

    paintSelection(p);

    QColor border = pointerMode ? QColor(148, 163, 184) : QColor(134, 239, 172);
    p.setPen(QPen(border, 4));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(f.adjusted(2, 2, -2, -2), 8, 8);

    if (resizing) {
        paintResize(p);
    }
}

void Overlay::paintSelection(QPainter &p) {
    if (!selectedHistory) {
        return;
    }
    QRectF r = selectedTransform.mapRect(actionBounds(selected));
    p.setPen(QPen(QColor(56, 189, 248), 1.5, Qt::DashLine));
    p.setBrush(Qt::NoBrush);
    p.drawRect(r);
    p.setPen(QPen(QColor(56, 189, 248), 2));
    p.setBrush(Qt::white);
    p.drawEllipse(r.bottomRight(), 6, 6);  // drag to resize
}

// ---------------------------------------------------------------- input

bool Overlay::event(QEvent *e) {
    if (e->type() == QEvent::NativeGesture) {  // pinch on the trackpad
        auto *gesture = static_cast<QNativeGestureEvent *>(e);
        if (gesture->gestureType() == Qt::ZoomNativeGesture) {
            zoomBy(1 + gesture->value(), gesture->position());
            return true;
        }
    }
    return QWidget::event(e);
}

void Overlay::wheelEvent(QWheelEvent *event) {
    QPointF delta = event->pixelDelta().isNull() ? QPointF(event->angleDelta()) / 4
                                                 : QPointF(event->pixelDelta());
    if (event->modifiers() & Qt::ControlModifier) {
        zoomBy(1 + delta.y() / 200, event->position());
    } else {  // two-finger drag
        viewAt(event->position()).offset += delta;
        sessionChanged = true;
        settleTimer.start();
        refresh();
    }
}

void Overlay::zoomBy(qreal factor, QPointF around) {
    View &view = viewAt(around);
    qreal zoom = qBound(0.2, view.zoom * factor, 6.0);
    qreal real = zoom / view.zoom;
    // Keep the point under the cursor where it is.
    QPointF origin = &view == &boardView ? frame().topLeft()
                     : &view == &pdfView                        ? frame().center()
                                                                : QPointF();
    view.offset = (view.offset - (around - origin)) * real + (around - origin);
    view.zoom = zoom;
    sessionChanged = true;
    settleTimer.start();
    deselect();
    refresh();
}

void Overlay::actualSize() {
    View &view = viewAt(cursorPos);
    view = View();
    refresh();
}

void Overlay::fitAll() {
    if (isSheetShown() && mode == Mode::Pdf) {
        pdfView = View();
        refresh();
        return;
    }
    bool board = isSheetShown();
    History &history = board ? boardInk : quickInk;
    View &view = board ? boardView : quickView;
    QRectF all = history.baked.bounds();
    for (const auto *actions : {&history.old, &history.live}) {
        for (const Action &action : *actions) {
            all |= actionBounds(action);
        }
    }
    view = View();
    if (!all.isEmpty()) {
        QRectF f = frame();
        view.zoom = qBound(0.2, qMin((f.width() - 80) / all.width(),
                                     (f.height() - 80) / all.height()), 2.0);
        view.offset = QPointF(f.width() / 2, f.height() / 2) - all.center() * view.zoom;
    }
    refresh();
}

void Overlay::press(QPointF position, qreal pressure, Qt::KeyboardModifiers modifiers) {
    cursorPos = lastPos = position;
    settleTimer.stop();  // you are drawing again: show the real picture
    moveTag(position);
    setFocus();
    if (resizing) {
        for (int i = 0; i < 8; ++i) {
            if (handleRect(i).contains(position)) {
                dragHandle = i;
                return;
            }
        }
        QHash<QString, QRectF> buttons = snapButtons();
        for (auto it = buttons.begin(); it != buttons.end(); ++it) {
            if (it.value().contains(position)) {
                snapFrame(it.key());
                return;
            }
        }
        return;
    }
    if (editor->isVisible()) {
        finishText(true);
        return;
    }
    if (spaceHeld) {
        panning = true;
        return;
    }
    Tool use = erasingWithPenTail ? Tool::Eraser : tool;
    if (use == Tool::Select) {
        selectAt(position);
        return;
    }
    deselect();
    if (use == Tool::Text) {
        startText(position);
        return;
    }

    current = Action();
    current.id = nextId++;
    current.tool = use;
    current.color = color;
    current.size = sizes[int(use)];
    current.texture = textures[int(use)];
    drawing = true;

    if (use == Tool::Laser || use == Tool::FadePen) {
        target = {nullptr, QTransform()};
        current.points = {{position, pressure}};
        fading.append({current, clock.elapsed()});
        fadeTimer.start();
    } else {
        target = targetAt(position);
        QPointF local = target.toScreen.inverted().map(position);
        current.points = {{local, pressure}};
        current.straight = modifiers & Qt::ShiftModifier;
        if (use == Tool::Stamp) {
            int number = 1;
            for (const auto *actions : {&target.history->old, &target.history->live}) {
                for (const Action &a : *actions) {
                    number += a.tool == Tool::Stamp;
                }
            }
            current.text = QString::number(number);
            qreal radius = 12 + current.size;
            current.points = {{local - QPointF(radius, radius), 1},
                              {local + QPointF(radius, radius), 1}};
        }
    }
    bar->hide();
    update();
}

void Overlay::drag(QPointF position, qreal pressure, Qt::KeyboardModifiers modifiers) {
    cursorPos = position;
    moveTag(position);
    if (resizing) {
        if (dragHandle >= 0) {
            QRectF r = frame();
            // Handles go clockwise from the top-left corner.
            if (dragHandle == 0 || dragHandle == 6 || dragHandle == 7) r.setLeft(position.x());
            if (dragHandle <= 2) r.setTop(position.y());
            if (dragHandle >= 2 && dragHandle <= 4) r.setRight(position.x());
            if (dragHandle >= 4 && dragHandle <= 6) r.setBottom(position.y());
            setFrame(r);
            refresh();
        }
        return;
    }
    if (panning) {
        viewAt(position).offset += position - lastPos;
        lastPos = position;
        sessionChanged = true;
        settleTimer.start();
        refresh();
        return;
    }
    if (moving || sizing) {
        QTransform back = selectedTransform.inverted();
        QPointF now = back.map(position), before = back.map(lastPos);
        if (moving) {
            moveAction(selected, now - before);
        } else {
            QRectF box = actionBounds(selected);
            QPointF anchor = box.topLeft();
            qreal sx = qBound(0.5, (now.x() - anchor.x()) / qMax(1.0, box.width()), 2.0);
            qreal sy = qBound(0.5, (now.y() - anchor.y()) / qMax(1.0, box.height()), 2.0);
            scaleAction(selected, anchor, sx, sy);
        }
        selectionChanged = true;
        lastPos = position;
        update();
        return;
    }
    if (!drawing) {
        return;
    }
    if (!target.history) {  // fade pen, laser
        fading.last().action.points.append({position, pressure});
        fading.last().born = clock.elapsed();
        update();
        return;
    }
    QPointF local = target.toScreen.inverted().map(position);
    if (current.tool == Tool::Stamp) {
        return;
    }
    // Move only part of the way to the new pressure, to hide sensor jitter.
    static const qreal ease[] = {0.6, 0.35, 0.15};
    qreal last = current.points.last().pressure;
    qreal smoothed = last + ease[settings.smoothing] * (pressure - last);

    current.straight = modifiers & Qt::ShiftModifier;
    if (isShape(current.tool)) {
        current.points = {current.points.first(), {local, 1}};
    } else if (current.straight) {
        QLineF line(current.points.first().position, local);
        line.setAngle(qRound(line.angle() / 15) * 15);  // snap to 15 degrees
        current.points = {current.points.first(), {line.p2(), smoothed}};
    } else {
        current.points.append({local, smoothed});
    }
    update();
}

void Overlay::release() {
    dragHandle = -1;
    panning = false;
    if (moving || sizing) {
        moving = sizing = false;
        applySelection();
        return;
    }
    if (!drawing) {
        return;
    }
    drawing = false;
    if (target.history) {
        if (isShape(current.tool) && current.points.size() < 2) {
            refresh();
            return;  // a click without a drag draws no shape
        }
        commit(target.history, current);
    } else if (!fading.isEmpty()) {
        fading.last().born = clock.elapsed();
    }
    refresh();
}

// Qt sends pen events here first. Ignoring one lets Qt turn it into a mouse
// event, which is how the pen can press toolbar buttons.
void Overlay::tabletEvent(QTabletEvent *event) {
    QPointF position = event->position();
    if (!drawing && !moving && !sizing && !panning && childAt(position.toPoint())) {
        event->ignore();
        return;
    }
    event->accept();
    if (event->type() == QEvent::TabletPress && event->button() == Qt::LeftButton) {
        erasingWithPenTail =
            event->pointerType() == QPointingDevice::PointerType::Eraser;
        updateCursor();
        takeKeyboard();
        press(position, event->pressure(), event->modifiers());
    } else if (event->type() == QEvent::TabletMove) {
        drag(position, event->pressure(), event->modifiers());
    } else if (event->type() == QEvent::TabletRelease &&
               event->button() == Qt::LeftButton) {
        release();
        erasingWithPenTail = false;
        updateCursor();
    }
}

void Overlay::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        takeKeyboard();
        press(event->position(), 0.5, event->modifiers());
    }
}

void Overlay::mouseMoveEvent(QMouseEvent *event) {
    cursorPos = event->position();
    moveTag(cursorPos);
    if (event->buttons() & Qt::LeftButton) {
        drag(event->position(), 0.5, event->modifiers());
    }
}

void Overlay::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        release();
    }
}

void Overlay::mouseDoubleClickEvent(QMouseEvent *event) {
    if (resizing) {
        finishResize();
    } else {
        mousePressEvent(event);
    }
}

void Overlay::resizeEvent(QResizeEvent *) { refresh(); }

// ---------------------------------------------------------------- keys

void Overlay::setTool(Tool next) {
    if (next <= Tool::FadePen) brushTool = next;
    if (isShape(next)) shapeTool = next;
    if (next != Tool::Select) deselect();
    tool = next;
    updateCursor();
    refresh();
}

// The pointer stays a plain shape; the logo above it shows tool and colour.
void Overlay::updateCursor() {
    Tool held = erasingWithPenTail ? Tool::Eraser : tool;
    setCursor(held == Tool::Select ? Qt::ArrowCursor
              : held == Tool::Text ? Qt::IBeamCursor
                                   : Qt::CrossCursor);
    toolTag->setTool(held, color);
}

// Hidden where it would be in the way: over panels, or with the Select arrow.
void Overlay::moveTag(QPointF pointer) {
    QPoint at = pointer.toPoint();
    toolTag->follow(at);
    toolTag->setVisible(!pointerMode && !resizing && tool != Tool::Select &&
                        rect().contains(at) && !childAt(at));
}

// After you switch desktops, macOS gives the keyboard to another app.
// Touching the board asks for it back.
void Overlay::takeKeyboard() {
    if (!isActiveWindow()) {
        activateApp();
        activateWindow();
    }
}

void Overlay::leaveEvent(QEvent *) { toolTag->hide(); }

void Overlay::hideEvent(QHideEvent *) { toolTag->hide(); }

void Overlay::nextColor() {
    if (tool == Tool::Eraser || tool == Tool::Select || tool == Tool::Laser) {
        setTool(brushTool);  // so the new colour shows straight away
    }
    color = (color + 1) % inkColorCount;
    updateCursor();
    refresh();
}

// step 0 cycles through five sizes; -1 and 1 change it a little.
void Overlay::nextWidth(int step) {
    qreal &size = sizes[int(tool)];
    if (step == 0) {
        static const qreal presets[] = {2, 4, 7, 12, 18};
        int next = 0;
        while (next < 5 && presets[next] <= size) ++next;
        size = presets[next % 5];
    } else {
        size = qBound(1.0, size + step, maxSize);
    }
    updateCursor();
    refresh();
}

// White ink on a white page would be invisible, and black on a black board.
void Overlay::useVisibleColor() {
    // An opened PDF is white paper; a notebook or board has the chosen theme.
    bool light = mode == Mode::Pdf ? !pdf.isBlank() || style.theme <= 2
                                   : style.theme <= 2 && style.opacity > 40;
    if (light && color == 0) color = 2;
    if (!light && color == 1) color = 0;
    updateCursor();
}

void Overlay::toolbarClicked(ToolButton button) {
    switch (button) {
    case ToolButton::Pointer: toggleDrawMode(); break;
    case ToolButton::Brush:
        // Pressing again steps through the group.
        setTool(tool != brushTool      ? brushTool
                : tool == Tool::FadePen ? Tool::Brush
                                        : Tool(int(tool) + 1));
        break;
    case ToolButton::Shapes:
        setTool(tool != shapeTool ? shapeTool
                : tool == Tool::Stamp ? Tool::Arrow : Tool(int(tool) + 1));
        break;
    case ToolButton::Text: setTool(Tool::Text); break;
    case ToolButton::Highlighter: setTool(Tool::Highlighter); break;
    case ToolButton::Laser: setTool(Tool::Laser); break;
    case ToolButton::Eraser: setTool(Tool::Eraser); break;
    case ToolButton::Color: nextColor(); break;
    case ToolButton::Width:
        toolPanel->setVisible(toolPanel->isHidden());
        refresh();
        break;
    case ToolButton::Clear: clearDesk(); break;
    case ToolButton::Collapse: toolbar->toggleCollapsed(); break;
    case ToolButton::Count: break;
    }
}

void Overlay::keyPressEvent(QKeyEvent *event) {
    int key = event->key();
    // Qt calls the Mac Cmd key "ControlModifier".
    bool cmd = event->modifiers() & Qt::ControlModifier;
    bool shift = event->modifiers() & Qt::ShiftModifier;

    if (editor->isVisible()) {
        if (key == Qt::Key_Escape) finishText(false);
        return;
    }
    if (resizing) {
        if (key == Qt::Key_Escape || key == Qt::Key_Return || key == Qt::Key_Enter) {
            finishResize();
        }
        return;
    }
    if (QKeySequence(event->keyCombination()) == QKeySequence(settings.sheetKey)) {
        toggleSheet();
        return;
    }
    if (cmd) {
        switch (key) {
        case Qt::Key_Z: shift ? redo() : undo(); break;
        case Qt::Key_K: clearDesk(); break;
        case Qt::Key_P: setTool(tool == Tool::Pen ? Tool::Brush : Tool::Pen); break;
        case Qt::Key_T: toggleTools(); break;
        case Qt::Key_N: newBoard(); break;
        case Qt::Key_O: openSession(); break;
        case Qt::Key_S: save(); break;
        case Qt::Key_W: endSession(); break;
        case Qt::Key_Q: quit(); break;
        case Qt::Key_Comma: showSettings(); break;
        case Qt::Key_V: paste(); break;
        case Qt::Key_D: duplicateSelection(); break;
        case Qt::Key_C:
        case Qt::Key_X:
            if (selectedHistory) {
                copied() = selected;
                QGuiApplication::clipboard()->setText(clipboardMarker);
                if (key == Qt::Key_X) deleteSelection();
            }
            break;
        case Qt::Key_Equal:
        case Qt::Key_Plus: zoomBy(1.2, cursorPos); break;
        case Qt::Key_Minus: zoomBy(1 / 1.2, cursorPos); break;
        case Qt::Key_0: fitAll(); break;
        case Qt::Key_1: actualSize(); break;
        default: break;
        }
        return;
    }

    switch (key) {
    case Qt::Key_B: case Qt::Key_1: setTool(Tool::Brush); break;
    case Qt::Key_P: toolbarClicked(ToolButton::Brush); break;
    case Qt::Key_A: setTool(tool == Tool::Arrow ? Tool::FlatArrow : Tool::Arrow); break;
    case Qt::Key_N: setTool(Tool::Pencil); break;
    case Qt::Key_R: setTool(Tool::Rect); break;
    case Qt::Key_D: setTool(Tool::Diamond); break;
    case Qt::Key_O: setTool(Tool::Oval); break;
    case Qt::Key_S: setTool(Tool::Stamp); break;
    case Qt::Key_2: toolbarClicked(ToolButton::Shapes); break;
    case Qt::Key_T: case Qt::Key_3: setTool(Tool::Text); break;
    case Qt::Key_H: case Qt::Key_4: setTool(Tool::Highlighter); break;
    case Qt::Key_L: case Qt::Key_5: setTool(Tool::Laser); break;
    case Qt::Key_E: case Qt::Key_6: setTool(Tool::Eraser); break;
    case Qt::Key_V: setTool(Tool::Select); break;
    case Qt::Key_7: nextColor(); break;
    case Qt::Key_8: nextWidth(0); break;
    case Qt::Key_BracketLeft: nextWidth(-1); break;
    case Qt::Key_BracketRight: nextWidth(1); break;
    case Qt::Key_Escape:
        deselect();
        panel->hide();
        refresh();
        break;
    case Qt::Key_Backspace: case Qt::Key_Delete: deleteSelection(); break;
    case Qt::Key_Space:
        if (!event->isAutoRepeat()) spaceHeld = true;
        break;
    case Qt::Key_Left:
        selectedHistory ? nudgeSelection({shift ? -10.0 : -1.0, 0}) : turnPages(-1);
        break;
    case Qt::Key_Right:
        selectedHistory ? nudgeSelection({shift ? 10.0 : 1.0, 0}) : turnPages(1);
        break;
    case Qt::Key_Up: nudgeSelection({0, shift ? -10.0 : -1.0}); break;
    case Qt::Key_Down: nudgeSelection({0, shift ? 10.0 : 1.0}); break;
    default: break;
    }
}

void Overlay::keyReleaseEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        spaceHeld = false;
    }
}
