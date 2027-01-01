#pragma once

#include "icons.h"

#include <QLinearGradient>
#include <QWidget>

// A small logo that floats above the pointer and shows the tool in your hand,
// in your ink colour. We draw it ourselves, so macOS cannot swap it out.
class ToolTag : public QWidget {
public:
    explicit ToolTag(QWidget *parent) : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);  // never gets in the way
        resize(28, 28);
        hide();  // appears when the pointer first moves
    }

    void setTool(Tool nextTool, int nextColor) {
        tool = nextTool;
        color = nextColor;
        update();
    }

    // Sits above the pointer, or below it at the very top of the screen.
    void follow(QPoint pointer) {
        int above = pointer.y() - height() - 12;
        move(pointer.x() - width() / 2, above >= 0 ? above : pointer.y() + 18);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);

        bool hasInk = tool != Tool::Eraser && tool != Tool::Laser;
        QBrush ink = hasInk ? inkBrush(color) : QBrush(QColor(17, 17, 17));
        if (tool == Tool::Laser) {
            ink = QColor("#ef4444");  // the laser is always red
        }
        if (ink.gradient()) {  // squeeze the whole gradient into the icon
            QLinearGradient small(8, 8, 32, 32);
            small.setStops(ink.gradient()->stops());
            ink = small;
        }

        // A round background: dark behind white ink, white behind the rest.
        p.setPen(QPen(QColor(156, 163, 175), 1));
        p.setBrush(hasInk && color == 0 ? QColor(31, 41, 55) : QColor(255, 255, 255));
        p.drawEllipse(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5));

        p.translate(2, 2);
        p.scale(0.6, 0.6);  // icons are drawn in a 40x40 box
        drawToolIcon(p, tool, ink);
    }

private:
    Tool tool = Tool::Brush;
    int color = 0;
};
