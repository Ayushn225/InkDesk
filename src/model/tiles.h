#pragma once

#include "action.h"

#include <QHash>
#include <QPoint>
#include <QtMath>

// Baked ink, stored as square pictures that exist only where you drew.
// Copying a TileMap is cheap: Qt shares the pixels until one side changes.
class TileMap {
public:
    static constexpr int pixels = 256;              // one tile is 256x256
    static constexpr qreal scale = 2.0;             // sharp on Retina
    static constexpr qreal span = pixels / scale;   // board units per tile
    static constexpr int maxTilesPerAction = 4000;  // safety limit

    void bake(const Action &action) {
        QRectF area = actionBounds(action);
        int left = qFloor(area.left() / span), right = qFloor(area.right() / span);
        int top = qFloor(area.top() / span), bottom = qFloor(area.bottom() / span);
        if (qint64(right - left + 1) * (bottom - top + 1) > maxTilesPerAction) {
            return;
        }
        for (int y = top; y <= bottom; ++y) {
            for (int x = left; x <= right; ++x) {
                QPoint key(x, y);
                if (!tiles.contains(key)) {
                    if (action.tool == Tool::Eraser) {
                        continue;  // nothing there to erase
                    }
                    QImage blank(pixels, pixels,
                                 QImage::Format_ARGB32_Premultiplied);
                    blank.fill(Qt::transparent);
                    tiles.insert(key, blank);
                }
                QPainter p(&tiles[key]);
                p.scale(scale, scale);
                p.translate(-x * span, -y * span);
                drawAction(p, action);
            }
        }
    }

    // Draws the tiles that touch "visible" (in board units).
    void draw(QPainter &p, const QRectF &visible) const {
        for (auto it = tiles.begin(); it != tiles.end(); ++it) {
            QRectF where(it.key().x() * span, it.key().y() * span, span, span);
            if (where.intersects(visible)) {
                p.drawImage(where, it.value());
            }
        }
    }

    QRectF bounds() const {
        QRectF all;
        for (auto it = tiles.begin(); it != tiles.end(); ++it) {
            all |= QRectF(it.key().x() * span, it.key().y() * span, span, span);
        }
        return all;
    }

    QHash<QPoint, QImage> tiles;
};
