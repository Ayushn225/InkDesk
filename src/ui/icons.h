#pragma once

#include "../model/action.h"

#include <QPainterPath>

// Our own line icons. Each one is drawn inside a 40x40 box at (0, 0).
// "color" can be a plain colour or a gradient.
inline void drawToolIcon(QPainter &p, Tool tool, const QBrush &color) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    QPen line(color, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(line);
    p.setBrush(Qt::NoBrush);

    switch (tool) {
    case Tool::Brush: {  // round artist's brush with a pointed tip, tilted
        p.translate(20, 20);
        p.rotate(45);  // drawn upright below, tip at the bottom
        p.drawRoundedRect(QRectF(-2, -17, 4, 17), 2, 2);  // thin handle
        p.drawRect(QRectF(-3.5, 0, 7, 5));                // metal band
        QPainterPath hairs(QPointF(-3.5, 6));
        hairs.cubicTo(-8, 11, -4, 15, 0, 19);  // left side, down to the tip
        hairs.cubicTo(4, 15, 8, 11, 3.5, 6);   // right side, back up
        hairs.closeSubpath();
        p.fillPath(hairs, color);
        break;
    }
    case Tool::Pen:  // fountain pen nib
        p.drawPolygon(QPolygonF({{8, 32}, {13, 18}, {24, 10}, {30, 16}, {22, 27}}));
        p.drawLine(QPointF(8, 32), QPointF(18, 22));
        p.drawEllipse(QPointF(19.5, 20.5), 2, 2);
        p.drawLine(QPointF(26, 7), QPointF(33, 14));
        break;
    case Tool::Pencil:
    case Tool::FadePen:
        p.drawPolygon(QPolygonF({{27, 7}, {33, 13}, {17, 29}, {9, 31}, {11, 23}}));
        p.drawLine(QPointF(23, 11), QPointF(29, 17));
        if (tool == Tool::FadePen) {
            p.setPen(QPen(color, 2.4, Qt::DotLine, Qt::RoundCap));
            p.drawLine(19, 34, 34, 34);
        }
        break;
    case Tool::Arrow:  // points up and to the right
        p.drawLine(10, 30, 29, 11);
        p.drawPolyline(QPolygonF({{18, 10}, {30, 10}, {30, 22}}));
        break;
    case Tool::FlatArrow:
        p.setPen(QPen(color, 1.6, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(8, 20, 32, 20);
        p.drawPolyline(QPolygonF({{26, 15}, {32, 20}, {26, 25}}));
        break;
    case Tool::Rect:
        p.drawRoundedRect(QRectF(8, 12, 24, 16), 2, 2);
        break;
    case Tool::Diamond:
        p.drawPolygon(QPolygonF({{20, 8}, {32, 20}, {20, 32}, {8, 20}}));
        break;
    case Tool::Oval:
        p.drawEllipse(QRectF(7, 12, 26, 16));
        break;
    case Tool::Stamp: {
        p.drawEllipse(QRectF(8, 8, 24, 24));
        QFont font = p.font();
        font.setPixelSize(14);
        font.setBold(true);
        p.setFont(font);
        p.drawText(QRectF(8, 8, 24, 24), Qt::AlignCenter, "1");
        break;
    }
    case Tool::Text:  // letter T with serifs
        p.drawPolyline(QPolygonF({{9, 14}, {9, 9}, {31, 9}, {31, 14}}));
        p.drawLine(20, 9, 20, 32);
        p.drawLine(15, 32, 25, 32);
        break;
    case Tool::Highlighter: {  // chunky marker, standing up, with its stripe
        p.drawRoundedRect(QRectF(13, 6, 14, 17), 3, 3);
        QPainterPath tip;
        tip.addPolygon(QPolygonF({{16, 23}, {24, 23}, {24, 27}, {16, 30}}));
        p.fillPath(tip, color);
        p.fillRect(QRectF(8, 32, 24, 4), color);
        break;
    }
    case Tool::Laser:  // a glowing dot
        p.setBrush(color);
        p.drawEllipse(QPointF(20, 20), 4, 4);
        for (int i = 0; i < 8; ++i) {  // eight rays around it
            p.save();
            p.translate(20, 20);
            p.rotate(i * 45);
            p.drawLine(9, 0, 13, 0);
            p.restore();
        }
        break;
    case Tool::Eraser: {  // tilted rubber eraser, with the line it rubs on
        p.drawLine(9, 34, 33, 34);
        p.translate(20, 19);
        p.rotate(-45);
        p.drawRoundedRect(QRectF(-14, -7, 28, 14), 3, 3);
        QPainterPath end;  // the filled half is the part that rubs
        end.addRoundedRect(QRectF(-14, -7, 11, 14), 3, 3);
        p.fillPath(end, color);
        break;
    }
    default:  // pointer: a plain mouse arrow
        p.drawPolygon(QPolygonF({{11, 6}, {31, 23}, {22, 24}, {27, 33}, {22, 35},
                                 {18, 26}, {11, 31}}));
        break;
    }
    p.restore();
}
