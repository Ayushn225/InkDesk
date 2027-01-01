#include "action.h"

#include <QLineF>
#include <QLinearGradient>
#include <QPainterPath>
#include <QtMath>

bool isShape(Tool tool) {
    return tool >= Tool::Arrow && tool <= Tool::Stamp;
}

// 0-7 are plain colours, 8 is rainbow, 9 is the gradient.
QBrush inkBrush(int color) {
    static const char *plain[] = {"#ffffff", "#111111", "#3b82f6", "#ef4444",
                                  "#22c55e", "#eab308", "#f97316", "#a855f7"};
    if (color < 8) {
        return QColor(plain[color]);
    }

    QLinearGradient g(0, 0, 600, 0);
    g.setSpread(QGradient::ReflectSpread);
    if (color == 8) {
        const char *rainbow[] = {"#ef4444", "#f97316", "#eab308",
                                 "#22c55e", "#3b82f6", "#a855f7"};
        for (int i = 0; i < 6; ++i) {
            g.setColorAt(i / 5.0, QColor(rainbow[i]));
        }
    } else {
        g.setColorAt(0.0, QColor("#06b6d4"));
        g.setColorAt(0.5, QColor("#a855f7"));
        g.setColorAt(1.0, QColor("#f97316"));
    }
    return g;
}

qreal strokeWidth(Tool tool, qreal size) {
    switch (tool) {
    case Tool::Brush: return size * 5;  // at full pressure
    case Tool::Highlighter: return size * 5;
    case Tool::Eraser: return size * 7.5;
    default: return size;
    }
}

static qreal strokeWidth(const Action &a) { return strokeWidth(a.tool, a.size); }

// A speckled version of a colour, like pencil lead on paper.
static QBrush grainBrush(const QColor &color) {
    QImage grain(64, 64, QImage::Format_ARGB32);
    grain.fill(Qt::transparent);
    quint32 random = 12345;  // fixed, so a stroke looks the same every time
    for (int y = 0; y < grain.height(); ++y) {
        for (int x = 0; x < grain.width(); ++x) {
            random = random * 1103515245 + 12345;
            if ((random >> 16) % 100 < 62) {
                grain.setPixelColor(x, y, color);
            }
        }
    }
    QBrush brush(grain);
    brush.setTransform(QTransform::fromScale(0.5, 0.5));  // fine grain on Retina
    return brush;
}

static QRectF cornerRect(const Action &a) {
    if (a.points.isEmpty()) {
        return {};
    }
    return QRectF(a.points.first().position, a.points.last().position)
        .normalized();
}

QRectF actionBounds(const Action &a) {
    if (a.points.isEmpty()) {
        return {};
    }
    QPointF low = a.points.first().position;
    QPointF high = low;
    for (const InkPoint &point : a.points) {
        low.setX(qMin(low.x(), point.position.x()));
        low.setY(qMin(low.y(), point.position.y()));
        high.setX(qMax(high.x(), point.position.x()));
        high.setY(qMax(high.y(), point.position.y()));
    }
    // Room for the pen width and for arrow heads.
    qreal margin = strokeWidth(a) / 2 + 2;
    if (a.tool == Tool::Arrow || a.tool == Tool::FlatArrow) {
        margin += a.size * 5;
    }
    return QRectF(low, high).adjusted(-margin, -margin, margin, margin);
}

bool actionHit(const Action &a, QPointF point) {
    if (a.tool == Tool::Eraser || a.points.isEmpty()) {
        return false;
    }
    if (a.tool == Tool::Image || a.tool == Tool::Text || isShape(a.tool)) {
        return actionBounds(a).contains(point);
    }
    qreal reach = strokeWidth(a) / 2 + 6;
    for (int i = 0; i < a.points.size(); ++i) {
        QPointF from = a.points[i > 0 ? i - 1 : 0].position;
        QPointF to = a.points[i].position;
        QPointF line = to - from;
        qreal length2 = QPointF::dotProduct(line, line);
        qreal t = length2 > 0
                      ? qBound(0.0, QPointF::dotProduct(point - from, line) /
                                        length2, 1.0)
                      : 0.0;
        if (QLineF(point, from + line * t).length() <= reach) {
            return true;
        }
    }
    return false;
}

// The brush changes width a little every 2 pixels, so there are no jumps.
static void drawBrush(QPainter &p, const Action &a, QPen pen) {
    for (int i = 0; i < a.points.size(); ++i) {
        const InkPoint &to = a.points[i];
        const InkPoint &from = a.points[i > 0 ? i - 1 : 0];
        int steps = qMax(1, qCeil(QLineF(from.position, to.position).length() / 2));

        QPointF start = from.position;
        for (int step = 1; step <= steps; ++step) {
            qreal t = qreal(step) / steps;
            QPointF end = from.position + (to.position - from.position) * t;
            qreal pressure = from.pressure + (to.pressure - from.pressure) * t;
            pen.setWidthF(1 + (strokeWidth(a) - 1) * pressure);
            p.setPen(pen);
            if (start == end) {
                p.drawPoint(end);
            } else {
                p.drawLine(start, end);
            }
            start = end;
        }
    }
}

static void drawArrowHead(QPainter &p, QPointF from, QPointF to, qreal size,
                          bool filled) {
    QLineF back(to, from);
    qreal length = qMin(size * 4 + 6, back.length());
    QLineF left = back, right = back;
    left.setLength(length);
    right.setLength(length);
    left.setAngle(back.angle() + 28);
    right.setAngle(back.angle() - 28);

    if (filled) {
        QPainterPath head(to);
        head.lineTo(left.p2());
        head.lineTo(right.p2());
        head.closeSubpath();
        p.fillPath(head, p.pen().brush());
    } else {
        p.drawLine(left);
        p.drawLine(right);
    }
}

void drawAction(QPainter &p, const Action &a) {
    if (a.points.isEmpty()) {
        return;
    }
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);

    QPen pen(inkBrush(a.color), strokeWidth(a), Qt::SolidLine, Qt::RoundCap,
             Qt::RoundJoin);
    QPointF first = a.points.first().position;
    QPointF last = a.points.last().position;
    QRectF box = cornerRect(a);

    if (a.texture == 1) {
        // The rainbow colours have no single colour, so use their first one.
        const QGradient *gradient = pen.brush().gradient();
        pen.setBrush(grainBrush(gradient ? gradient->stops().first().second
                                         : pen.color()));
    } else if (a.texture == 2) {
        pen.setStyle(Qt::DashLine);
    } else if (a.texture == 3) {
        pen.setStyle(Qt::DotLine);
    }
    if (a.tool == Tool::Eraser) {
        p.setCompositionMode(QPainter::CompositionMode_Clear);
        pen.setBrush(Qt::white);
    }
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    switch (a.tool) {
    case Tool::Brush:
        drawBrush(p, a, pen);
        break;
    case Tool::Highlighter:
        p.setOpacity(0.4);  // see-through, so text stays readable
        [[fallthrough]];
    case Tool::Pen:
    case Tool::Pencil:
    case Tool::FadePen:
    case Tool::Laser:
    case Tool::Eraser: {
        // One path, so see-through ink does not darken where it overlaps.
        QPainterPath path(first);
        for (const InkPoint &point : a.points) {
            path.lineTo(point.position);
        }
        p.drawPath(path);
        if (a.points.size() == 1 || first == last) {
            p.drawPoint(first);
        }
        break;
    }
    case Tool::Arrow:
    case Tool::FlatArrow:
        p.drawLine(first, last);
        drawArrowHead(p, first, last, a.size, a.tool == Tool::Arrow);
        break;
    case Tool::Rect:
        p.drawRect(box);
        break;
    case Tool::Diamond: {
        QPolygonF diamond;
        diamond << QPointF(box.center().x(), box.top())
                << QPointF(box.right(), box.center().y())
                << QPointF(box.center().x(), box.bottom())
                << QPointF(box.left(), box.center().y());
        p.drawPolygon(diamond);
        break;
    }
    case Tool::Oval:
        p.drawEllipse(box);
        break;
    case Tool::Stamp: {
        p.drawEllipse(box);
        QFont font = p.font();
        font.setPixelSize(qMax(1, int(box.height() * 0.55)));
        p.setFont(font);
        p.drawText(box, Qt::AlignCenter, a.text);
        break;
    }
    case Tool::Text: {
        QFont font = p.font();
        font.setPixelSize(qMax(1, int(box.height() * 0.8)));
        p.setFont(font);
        p.drawText(box, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextDontClip,
                   a.text);
        break;
    }
    case Tool::Image:
        p.drawImage(box, a.image);
        break;
    case Tool::Select:
        break;
    }
    p.restore();
}

void moveAction(Action &a, QPointF delta) {
    for (InkPoint &point : a.points) {
        point.position += delta;
    }
}

void scaleAction(Action &a, QPointF anchor, qreal sx, qreal sy) {
    for (InkPoint &point : a.points) {
        QPointF d = point.position - anchor;
        point.position = anchor + QPointF(d.x() * sx, d.y() * sy);
    }
}
