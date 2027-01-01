#pragma once

#include <QCryptographicHash>
#include <QFile>
#include <QHash>
#include <QImage>
#include <QPainter>
#include <QPdfDocument>

// A PDF opened for reading, with a small cache of drawn pages.
class PdfPages {
public:
    bool open(const QString &path) {
        cache.clear();
        return doc.load(path) == QPdfDocument::Error::None && doc.pageCount() > 0;
    }

    void close() {
        cache.clear();
        doc.close();
    }

    int count() const { return doc.pageCount(); }
    QSizeF size(int page) const { return doc.pagePointSize(page); }

    // The page drawn about "width" pixels wide, on white.
    QImage image(int page, int width) {
        width = qBound(100, width, 3200);
        auto found = cache.find(page);
        if (found != cache.end() && qAbs(found->width() - width) < width / 8) {
            return *found;
        }
        QSizeF points = size(page);
        QSize target(width, qMax(1, int(width * points.height() / points.width())));
        QImage sheet(target, QImage::Format_ARGB32_Premultiplied);
        sheet.fill(Qt::white);
        QPainter p(&sheet);
        p.drawImage(0, 0, doc.render(page, target));
        p.end();
        cache.insert(page, sheet);
        return sheet;
    }

    // Forgets pages outside [first, last].
    void keepOnly(int first, int last) {
        for (auto it = cache.begin(); it != cache.end();) {
            it = (it.key() < first || it.key() > last) ? cache.erase(it) : ++it;
        }
    }

    // Lets the app warn when the book file has changed since the notes.
    static QString fingerprint(const QString &path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            return {};
        }
        QByteArray start = file.read(1024 * 1024);
        start += QByteArray::number(file.size());
        return QCryptographicHash::hash(start, QCryptographicHash::Sha1).toHex();
    }

private:
    QPdfDocument doc;
    QHash<int, QImage> cache;
};
