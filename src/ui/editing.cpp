// Changing what is on the board: undo, selection, text, paste, resize frame.
#include "overlay.h"

#include <QApplication>
#include <QClipboard>
#include <QFontMetricsF>
#include <QPainterPath>

Action &Overlay::copied() {
    static Action action;
    return action;
}

// ---------------------------------------------------------------- undo

// Remembers which surfaces changed together, so one Cmd+Z takes back one step.
void Overlay::remember(const QVector<History *> &changed) {
    undoOrder.append(changed);
    redoOrder.clear();
    while (undoOrder.size() > settings.undoDepth) {
        undoOrder.removeFirst();
    }
}

void Overlay::commit(History *history, const Action &action) {
    history->depth = settings.undoDepth;
    history->add(action);
    remember({history});
}

void Overlay::undo() {
    drawing = false;
    deselect();
    if (!undoOrder.isEmpty()) {
        QVector<History *> step = undoOrder.takeLast();
        for (History *history : step) {
            history->undo();
        }
        redoOrder.append(step);
    }
    refresh();
}

void Overlay::redo() {
    drawing = false;
    deselect();
    if (!redoOrder.isEmpty()) {
        QVector<History *> step = redoOrder.takeLast();
        for (History *history : step) {
            history->redo();
        }
        undoOrder.append(step);
    }
    refresh();
}

void Overlay::clearDesk() {
    drawing = false;
    deselect();
    fading.clear();
    QVector<History *> changed;
    for (History *history : surfaces()) {
        if (history->clear()) {
            changed.append(history);
        }
    }
    if (!changed.isEmpty()) {
        remember(changed);
    }
    refresh();
}

// ---------------------------------------------------------------- selection

void Overlay::selectAt(QPointF screen) {
    lastPos = screen;
    if (selectedHistory) {
        QRectF r = selectedTransform.mapRect(actionBounds(selected));
        if (QLineF(screen, r.bottomRight()).length() < 12) {
            sizing = true;
            return;
        }
        if (r.contains(screen)) {
            moving = true;
            return;
        }
    }
    deselect();
    Target hit = targetAt(screen);
    QPointF local = hit.toScreen.inverted().map(screen);
    for (int i = hit.history->live.size() - 1; i >= 0; --i) {
        if (actionHit(hit.history->live[i], local)) {
            selectedHistory = hit.history;
            selectedTransform = hit.toScreen;
            selected = hit.history->live[i];
            selectionChanged = false;
            moving = true;
            break;
        }
    }
    update();
}

void Overlay::applySelection() {
    if (selectedHistory && selectionChanged) {
        selectedHistory->replace(selected);
        remember({selectedHistory});
        selectionChanged = false;
    }
    refresh();
}

void Overlay::deselect() {
    selectedHistory = nullptr;
    moving = sizing = selectionChanged = false;
    update();
}

void Overlay::deleteSelection() {
    if (selectedHistory) {
        selectedHistory->remove(selected.id);
        remember({selectedHistory});
        deselect();
        refresh();
    }
}

void Overlay::duplicateSelection() {
    if (!selectedHistory) {
        return;
    }
    Action copy = selected;
    copy.id = nextId++;
    moveAction(copy, {20, 20});
    commit(selectedHistory, copy);
    selected = copy;
    refresh();
}

void Overlay::nudgeSelection(QPointF screenDelta) {
    if (selectedHistory) {
        qreal zoom = selectedTransform.m11();
        moveAction(selected, screenDelta / zoom);
        selectionChanged = true;
        applySelection();
    }
}

// ---------------------------------------------------------------- paste

void Overlay::paste() {
    QClipboard *clipboard = QGuiApplication::clipboard();
    QPointF at = frame().contains(cursorPos) ? cursorPos : frame().center();
    Target where = targetAt(at);
    QPointF local = where.toScreen.inverted().map(at);
    qreal zoom = where.toScreen.m11();

    Action action;
    QImage image = clipboard->image();
    if (!image.isNull()) {
        // Screenshots have 2 pixels per point. Also keep them inside the frame.
        QSizeF size = QSizeF(image.size()) / devicePixelRatioF() / zoom;
        qreal limit = frame().width() * 0.6 / zoom;
        if (size.width() > limit) {
            size *= limit / size.width();
        }
        if (image.width() > 2000) {
            image = image.scaledToWidth(2000, Qt::SmoothTransformation);
        }
        action.tool = Tool::Image;
        action.image = image;
        action.points = {{local, 1}, {local + QPointF(size.width(), size.height()), 1}};
    } else if (clipboard->text() == "inkdesk:object" && !copied().points.isEmpty()) {
        action = copied();
        moveAction(action, local - actionBounds(action).topLeft());
    } else {
        return;
    }
    action.id = nextId++;
    commit(where.history, action);

    setTool(Tool::Select);  // so it can be moved or resized right away
    selectedHistory = where.history;
    selectedTransform = where.toScreen;
    selected = action;
    refresh();
}

// ---------------------------------------------------------------- text

void Overlay::startText(QPointF screen) {
    textTarget = targetAt(screen);
    textPosition = screen;
    editor->clear();
    editor->setGeometry(int(screen.x()), int(screen.y()) - 16, 280, 32);
    editor->show();
    editor->setFocus();
}

void Overlay::finishText(bool keep) {
    QString text = editor->text().trimmed();
    editor->hide();
    setFocus();
    if (!keep || text.isEmpty() || !textTarget.history) {
        return;
    }
    Action action;
    action.id = nextId++;
    action.tool = Tool::Text;
    action.color = color;
    action.size = sizes[int(Tool::Text)];
    action.text = text;

    qreal height = 20 + action.size * 3;
    QFont font = this->font();
    font.setPixelSize(int(height * 0.8));
    qreal width = QFontMetricsF(font).horizontalAdvance(text) + 6;
    QPointF local = textTarget.toScreen.inverted().map(textPosition);
    action.points = {{local - QPointF(0, height / 2), 1},
                     {local + QPointF(width, height / 2), 1}};
    commit(textTarget.history, action);
    refresh();
}

// ---------------------------------------------------------------- frame

void Overlay::startResize() {
    deselect();
    panel->hide();
    toolbarWasShown = !toolbar->isHidden();
    toolbar->hide();  // it would cover the snap buttons
    toolPanel->hide();
    resizing = true;
    if (!hasSheet()) {
        backgroundShown = true;  // in Default mode you resize the background
    }
    refresh();
}

// Handles go clockwise from the top-left corner.
QRectF Overlay::handleRect(int index) const {
    static const QPointF places[] = {{0, 0},   {0.5, 0}, {1, 0},   {1, 0.5},
                                     {1, 1},   {0.5, 1}, {0, 1},   {0, 0.5}};
    QRectF f = frame();
    QPointF c(f.x() + f.width() * places[index].x(),
              f.y() + f.height() * places[index].y());
    return QRectF(c - QPointF(9, 9), QSizeF(18, 18));
}

QHash<QString, QRectF> Overlay::snapButtons() const {
    static const QVector<QPair<QString, QPointF>> places = {
        {"top-left", {0.1, 0.1}},    {"top", {0.5, 0.1}},
        {"top-right", {0.9, 0.1}},   {"left", {0.1, 0.5}},
        {"centre", {0.5, 0.5}},      {"right", {0.9, 0.5}},
        {"bottom-left", {0.1, 0.9}}, {"bottom", {0.5, 0.9}},
        {"bottom-right", {0.9, 0.9}}};
    QRectF f = frame();
    QHash<QString, QRectF> buttons;
    for (const auto &place : places) {
        QPointF c(f.x() + f.width() * place.second.x(),
                  f.y() + f.height() * place.second.y());
        buttons.insert(place.first, QRectF(c - QPointF(18, 18), QSizeF(36, 36)));
    }
    if (mode == Mode::Pdf) {
        buttons.insert("Fit to spread",
                       QRectF(f.center() + QPointF(-70, 40), QSizeF(140, 34)));
    }
    return buttons;
}

// Pressing the same snap button again steps through its sizes.
void Overlay::snapFrame(const QString &where) {
    if (where == "Fit to spread") {
        fitFrameToSpread();
        refresh();
        return;
    }
    snapStep = where == lastSnap ? (snapStep + 1) % 3 : 0;
    lastSnap = where;
    qreal W = width(), H = height();
    if (where == "centre") {
        qreal share = 1.0 - snapStep * 0.1;  // 100, 90, 80 %
        setFrame(QRectF(W * (1 - share) / 2, H * (1 - share) / 2, W * share, H * share));
    } else {
        qreal share = 0.3 + snapStep * 0.2;  // 30, 50, 70 %
        bool left = where.contains("left"), right = where.contains("right");
        bool top = where.startsWith("top"), bottom = where.startsWith("bottom");
        qreal w = left || right ? W * share : W;
        qreal h = top || bottom ? H * share : H;
        setFrame(QRectF(right ? W - w : 0, bottom ? H - h : 0, w, h));
    }
    refresh();
}

void Overlay::finishResize() {
    resizing = false;
    toolbar->setVisible(toolbarWasShown);
    refresh();
}

void Overlay::fitFrameToSpread() {
    if (mode != Mode::Pdf) {
        return;
    }
    qreal total = 0, tallest = 1;
    for (int i : visiblePages()) {
        total += pdf.size(i).width();
        tallest = qMax(tallest, pdf.size(i).height());
    }
    qreal scale = qMin((width() - 24) / total, (height() - 24) / tallest);
    QSizeF size(total * scale + 24, tallest * scale + 24);
    setFrame(QRectF((width() - size.width()) / 2, (height() - size.height()) / 2,
                    size.width(), size.height()));
    pdfView = View();
}

void Overlay::paintResize(QPainter &p) {
    QRectF f = frame();
    p.setPen(QPen(Qt::white, 2, Qt::DashLine));
    p.setBrush(QColor(30, 41, 59, 90));
    p.drawRect(f);
    p.setPen(QPen(QColor(17, 17, 17), 2));
    p.setBrush(Qt::white);
    for (int i = 0; i < 8; ++i) {
        p.drawEllipse(handleRect(i).adjusted(2, 2, -2, -2));
    }
    QHash<QString, QRectF> buttons = snapButtons();
    for (auto it = buttons.begin(); it != buttons.end(); ++it) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 220));
        p.drawRoundedRect(it.value(), 8, 8);
        p.setPen(QColor(17, 17, 17));
        if (it.key() == "Fit to spread") {
            p.drawText(it.value(), Qt::AlignCenter, it.key());
        } else {
            // A small picture of where the frame will go.
            QRectF box = it.value().adjusted(8, 8, -8, -8);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(17, 17, 17), 1.5));
            p.drawRect(box);
            QString k = it.key();
            QRectF part = box;
            if (k.contains("left")) part.setRight(box.center().x());
            if (k.contains("right")) part.setLeft(box.center().x());
            if (k.startsWith("top")) part.setBottom(box.center().y());
            if (k.startsWith("bottom")) part.setTop(box.center().y());
            if (k == "centre") part = box.adjusted(4, 4, -4, -4);
            p.fillRect(part, QColor(17, 17, 17));
        }
    }
    p.setPen(Qt::white);
    p.drawText(f.adjusted(0, -60, 0, -60), Qt::AlignCenter,
               "Double-click or Enter to apply");
}
