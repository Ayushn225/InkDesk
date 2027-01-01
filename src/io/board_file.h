#pragma once

#include "../model/tiles.h"
#include "zip.h"

#include <QBuffer>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

// The inside of .inkboard and .inknotes files: manifest.json plus PNG tiles.
namespace boardfile {

constexpr int version = 1;

inline void putTiles(zip::Entries &entries, const QString &folder,
                     const TileMap &map) {
    // Tiles that did not change keep the PNG made last time.
    static QHash<qint64, QByteArray> encoded;
    if (encoded.size() > 4000) {
        encoded.clear();
    }
    for (auto it = map.tiles.begin(); it != map.tiles.end(); ++it) {
        QByteArray &png = encoded[it.value().cacheKey()];
        if (png.isEmpty()) {
            QBuffer buffer(&png);
            buffer.open(QIODevice::WriteOnly);
            it.value().save(&buffer, "PNG");
        }
        entries.insert(QString("%1t_%2_%3.png")
                           .arg(folder)
                           .arg(it.key().x())
                           .arg(it.key().y()),
                       png);
    }
}

// Reads the tiles in "folder". Returns false if any tile is not as expected.
inline bool getTiles(const zip::Entries &entries, const QString &folder,
                     TileMap &map) {
    static const QRegularExpression pattern("^t_(-?\\d{1,6})_(-?\\d{1,6})\\.png$");
    for (auto it = entries.begin(); it != entries.end(); ++it) {
        if (!it.key().startsWith(folder)) {
            continue;
        }
        auto match = pattern.match(it.key().mid(folder.size()));
        if (!match.hasMatch()) {
            return false;
        }
        QByteArray png = it.value();
        QBuffer buffer(&png);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer, "PNG");
        // Check the size before decoding, so a bad file cannot use up memory.
        if (reader.size() != QSize(TileMap::pixels, TileMap::pixels)) {
            return false;
        }
        QImage tile = reader.read();
        if (tile.isNull()) {
            return false;
        }
        map.tiles.insert({match.captured(1).toInt(), match.captured(2).toInt()},
                         tile.convertToFormat(QImage::Format_ARGB32_Premultiplied));
    }
    return true;
}

inline void putManifest(zip::Entries &entries, QJsonObject manifest) {
    manifest["version"] = version;
    entries.insert("manifest.json", QJsonDocument(manifest).toJson());
}

inline bool getManifest(const zip::Entries &entries, QJsonObject &manifest) {
    manifest = QJsonDocument::fromJson(entries.value("manifest.json")).object();
    return manifest.value("version").toInt() == version;
}

}  // namespace boardfile
