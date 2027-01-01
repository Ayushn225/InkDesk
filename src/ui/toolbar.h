#pragma once

#include "icons.h"

#include <QLabel>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QWidget>
#include <functional>

enum class ToolButton {
    Pointer, Brush, Shapes, Text, Highlighter, Laser, Eraser,
    Color, Width, Clear, Collapse, Count
};

// The floating toolbar. Drag it by the dotted handle on the left (or top).
class Toolbar : public QWidget {
public:
    struct State {
        Tool brushTool, shapeTool, active;
        int color;
        int width;  // 0 (thin) to 4 (thick)
    };

    Toolbar(QWidget *parent, std::function<void(ToolButton)> onClick,
            std::function<State()> state)
        : QWidget(parent), clicked(onClick), current(state) {
        setCursor(Qt::ArrowCursor);
        setMouseTracking(true);  // to know which button you are over
        // Our own name tag: a system tooltip would open behind the overlay.
        hint = new QLabel(parent);
        hint->setObjectName("hint");
        hint->setAttribute(Qt::WA_TransparentForMouseEvents);
        hint->setStyleSheet("background:#2b3142; color:white; border-radius:6px;"
                            " padding:3px 8px;");
        hint->hide();
        relayout();
    }

    void setVertical(bool on) {
        vertical = on;
        relayout();
    }

    // The pointer button is a big block; the others are square cells after it.
    QRect buttonRect(ToolButton button) const {
        if (button == ToolButton::Pointer) {
            return vertical ? QRect(0, 0, thick, big) : QRect(0, 0, big, thick);
        }
        int index = collapsed ? 0 : int(button) - 1;  // collapsed: only Collapse
        int at = big + 4 + index * cell;
        int side = (thick - cell) / 2;
        return vertical ? QRect(side, at, cell, cell) : QRect(at, side, cell, cell);
    }

    void toggleCollapsed() {
        collapsed = !collapsed;
        relayout();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QColor ink(17, 17, 17);
        p.setPen(QPen(ink, 2.5));
        p.setBrush(Qt::white);
        // A slim bar for the tools, then the bigger pointer block on top of it.
        QRectF bar = vertical ? QRectF(8, big - 12, thick - 16, height() - big + 10)
                              : QRectF(big - 12, 8, width() - big + 10, thick - 16);
        p.drawRoundedRect(bar, 10, 10);
        QRectF block = QRectF(buttonRect(ToolButton::Pointer)).adjusted(1.5, 1.5, -1.5, -1.5);
        p.drawRoundedRect(block, 14, 14);

        p.setPen(Qt::NoPen);
        p.setBrush(ink);
        for (int row = -1; row <= 1; ++row) {  // dotted drag handles, both sides
            for (int side : {8, big - 8}) {
                QPointF dot(side, thick / 2 + row * 7);
                p.drawEllipse(vertical ? QPointF(dot.y(), dot.x()) : dot, 1.8, 1.8);
            }
        }

        State s = current();
        for (int i = 0; i < int(ToolButton::Count); ++i) {
            ToolButton button = ToolButton(i);
            if (isFoldedAway(button)) {
                continue;
            }
            QRect r = buttonRect(button);
            if (i == hovered && button != ToolButton::Pointer) {
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(203, 213, 225));
                p.drawRoundedRect(r.adjusted(2, 2, -2, -2), 8, 8);
            }
            if (isActive(button, s.active)) {
                p.setPen(QPen(ink, 2));
                p.setBrush(QColor(220, 252, 231));
                p.drawRoundedRect(r.adjusted(3, 3, -3, -3), 8, 8);
            }
            p.save();
            p.translate(r.center() - QPoint(19, 19));
            paintButton(p, button, s);
            p.restore();
        }
    }

    void mousePressEvent(QMouseEvent *event) override {
        pressedAt = event->position().toPoint();
        for (int i = 0; i < int(ToolButton::Count); ++i) {
            ToolButton button = ToolButton(i);
            // The edges of the pointer block are the drag handles.
            QRect r = buttonRect(button);
            if (button == ToolButton::Pointer) {
                r = vertical ? r.adjusted(0, 15, 0, -15) : r.adjusted(15, 0, -15, 0);
            }
            if (!isFoldedAway(button) && r.contains(pressedAt)) {
                dragging = false;
                clicked(button);
                return;
            }
        }
        dragging = true;
    }

    void leaveEvent(QEvent *) override { hover(-1); }
    void hideEvent(QHideEvent *) override { hover(-1); }

    void mouseMoveEvent(QMouseEvent *event) override {
        int over = -1;
        for (int i = 0; i < int(ToolButton::Count); ++i) {
            if (!isFoldedAway(ToolButton(i)) &&
                buttonRect(ToolButton(i)).contains(event->position().toPoint())) {
                over = i;
            }
        }
        hover(dragging ? -1 : over);
        if (dragging) {
            QPoint target = pos() + event->position().toPoint() - pressedAt;
            QRect area = parentWidget()->rect();
            move(qBound(0, target.x(), qMax(0, area.width() - width())),
                 qBound(0, target.y(), qMax(0, area.height() - height())));
        }
    }

    void mouseReleaseEvent(QMouseEvent *) override { dragging = false; }

private:
    static constexpr int cell = 40;
    static constexpr int big = 70;    // length of the pointer block
    static constexpr int thick = 62;  // height when horizontal
    std::function<void(ToolButton)> clicked;
    std::function<State()> current;
    bool vertical = false;
    bool collapsed = false;
    bool dragging = false;
    QPoint pressedAt;
    int hovered = -1;  // the button under the pointer
    QLabel *hint;

    // Lights up a button and shows its name beside it. -1 means none.
    void hover(int button) {
        if (button == hovered) {
            return;
        }
        hovered = button;
        update();
        if (button < 0) {
            hint->hide();
            return;
        }
        static const char *names[] = {"Pointer (click through)", "Brush and pens (P)",
                                      "Shapes (2)", "Text (T)", "Highlighter (H)",
                                      "Laser (L)", "Eraser (E)", "Colour (7)",
                                      "Size and style", "Clear all", "Fold toolbar"};
        hint->setText(names[button]);
        hint->adjustSize();
        QRect r = buttonRect(ToolButton(button)).translated(pos());
        hint->move(vertical ? QPoint(r.right() + 16, r.center().y() - hint->height() / 2)
                            : QPoint(r.center().x() - hint->width() / 2, r.bottom() + 14));
        hint->raise();
        hint->show();
    }

    bool isFoldedAway(ToolButton button) const {
        return collapsed && button != ToolButton::Pointer && button != ToolButton::Collapse;
    }

    void relayout() {
        int cells = collapsed ? 1 : int(ToolButton::Count) - 1;
        int length = big + 4 + cells * cell + 4;
        resize(vertical ? QSize(thick, length) : QSize(length, thick));
        update();
    }

    static bool isActive(ToolButton button, Tool tool) {
        switch (button) {
        case ToolButton::Brush: return tool <= Tool::FadePen;
        case ToolButton::Shapes: return isShape(tool);
        case ToolButton::Text: return tool == Tool::Text;
        case ToolButton::Highlighter: return tool == Tool::Highlighter;
        case ToolButton::Laser: return tool == Tool::Laser;
        case ToolButton::Eraser: return tool == Tool::Eraser;
        default: return false;
        }
    }

    void paintButton(QPainter &p, ToolButton button, const State &s) const {
        QColor ink(17, 17, 17);
        p.setBrush(Qt::NoBrush);
        switch (button) {
        case ToolButton::Pointer: drawToolIcon(p, Tool::Select, ink); break;
        case ToolButton::Brush: drawToolIcon(p, s.brushTool, ink); break;
        case ToolButton::Shapes: drawToolIcon(p, s.shapeTool, ink); break;
        case ToolButton::Text: drawToolIcon(p, Tool::Text, ink); break;
        case ToolButton::Highlighter: drawToolIcon(p, Tool::Highlighter, ink); break;
        case ToolButton::Laser: drawToolIcon(p, Tool::Laser, ink); break;
        case ToolButton::Eraser: drawToolIcon(p, Tool::Eraser, ink); break;
        case ToolButton::Color: {
            QBrush fill = inkBrush(s.color);
            if (s.color >= 8) {  // show the whole gradient in the small square
                QLinearGradient small(9, 9, 31, 31);
                small.setStops(fill.gradient()->stops());
                fill = small;
            }
            p.setPen(QPen(ink, 2.4));
            p.setBrush(fill);
            p.drawRoundedRect(QRectF(9, 9, 22, 22), 5, 5);
            break;
        }
        case ToolButton::Width:  // three lines; the chosen width is the thick one
            p.setPen(QPen(ink, 1.5 + s.width * 1.5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(10, 28, 30, 28);
            p.setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(10, 12, 30, 12);
            p.drawLine(10, 19, 30, 19);
            break;
        case ToolButton::Clear:  // rubbish bin
            p.setPen(QPen(ink, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawLine(9, 12, 31, 12);
            p.drawPolyline(QPolygonF({{16, 12}, {16, 8}, {24, 8}, {24, 12}}));
            p.drawPolyline(QPolygonF({{12, 12}, {14, 33}, {26, 33}, {28, 12}}));
            p.drawLine(17, 18, 18, 27);
            p.drawLine(23, 18, 22, 27);
            break;
        case ToolButton::Collapse:
            p.setPen(QPen(ink, 2.5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(24, 12, collapsed ? 30 : 16, 20);
            p.drawLine(collapsed ? 30 : 16, 20, 24, 28);
            break;
        case ToolButton::Count: break;
        }
    }
};
