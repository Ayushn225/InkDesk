#pragma once

#include <QImage>
#include <QPainter>
#include <QPointF>
#include <QString>
#include <QVector>

enum class Tool {
    Brush, Pen, Pencil, FadePen,                        // brush group
    Arrow, FlatArrow, Rect, Diamond, Oval, Stamp,       // shapes
    Text, Highlighter, Laser, Eraser, Select,
    Image                                               // pasted picture
};

struct InkPoint {
    QPointF position;
    qreal pressure = 0.5;  // 0.0 (barely touching) to 1.0 (hardest)
};

// One thing you did on a board: a stroke, shape, text or picture.
// Strokes use every point. Shapes, text and pictures use two corners.
struct Action {
    quint64 id = 0;
    Tool tool = Tool::Pen;
    int color = 0;
    qreal size = 4;  // one of the five widths
    QVector<InkPoint> points;
    QString text;
    QImage image;
    bool straight = false;  // Shift: a straight line
    int texture = 0;        // Smooth, Grain, Dashed, Dotted
};

constexpr int inkColorCount = 10;
constexpr int toolCount = int(Tool::Image) + 1;
constexpr int textureCount = 4;
constexpr qreal maxSize = 20;

bool isShape(Tool tool);
QBrush inkBrush(int color);
qreal strokeWidth(Tool tool, qreal size);  // width on screen, in pixels
QRectF actionBounds(const Action &action);
bool actionHit(const Action &action, QPointF point);
void drawAction(QPainter &p, const Action &action);
void moveAction(Action &action, QPointF delta);
void scaleAction(Action &action, QPointF anchor, qreal sx, qreal sy);
