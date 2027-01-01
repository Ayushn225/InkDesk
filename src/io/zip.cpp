#include "zip.h"

#include <QDataStream>
#include <QFile>
#include <QSaveFile>
#include <QtEndian>

#include <zlib.h>

namespace {

constexpr qint64 maxFileSize = 512 * 1024 * 1024;
constexpr int maxEntries = 60000;

quint32 checksum(const QByteArray &data) {
    return quint32(crc32(0, reinterpret_cast<const Bytef *>(data.constData()),
                         uInt(data.size())));
}

}  // namespace

bool zip::write(const QString &path, const Entries &entries) {
    QByteArray body, directory;
    QDataStream out(&body, QIODevice::WriteOnly);
    QDataStream dir(&directory, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    dir.setByteOrder(QDataStream::LittleEndian);

    for (auto it = entries.begin(); it != entries.end(); ++it) {
        QByteArray name = it.key().toUtf8();
        quint32 size = quint32(it.value().size());
        quint32 crc = checksum(it.value());
        quint32 offset = quint32(out.device()->pos());

        out << quint32(0x04034b50) << quint16(20) << quint16(0x800)
            << quint16(0) << quint32(0) << crc << size << size
            << quint16(name.size()) << quint16(0);
        out.writeRawData(name.constData(), name.size());
        out.writeRawData(it.value().constData(), int(size));

        dir << quint32(0x02014b50) << quint16(20) << quint16(20)
            << quint16(0x800) << quint16(0) << quint32(0) << crc << size
            << size << quint16(name.size()) << quint16(0) << quint16(0)
            << quint16(0) << quint16(0) << quint32(0) << offset;
        dir.writeRawData(name.constData(), name.size());
    }

    quint32 directoryStart = quint32(body.size());
    QByteArray end;
    QDataStream tail(&end, QIODevice::WriteOnly);
    tail.setByteOrder(QDataStream::LittleEndian);
    tail << quint32(0x06054b50) << quint16(0) << quint16(0)
         << quint16(entries.size()) << quint16(entries.size())
         << quint32(directory.size()) << directoryStart << quint16(0);

    // QSaveFile replaces the old file only if everything was written.
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.write(body);
    file.write(directory);
    file.write(end);
    return file.commit();
}

bool zip::read(const QString &path, Entries &entries) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxFileSize) {
        return false;
    }
    const QByteArray data = file.readAll();
    const qint64 size = data.size();
    auto u16 = [&](qint64 at) { return qFromLittleEndian<quint16>(data.constData() + at); };
    auto u32 = [&](qint64 at) { return qFromLittleEndian<quint32>(data.constData() + at); };

    qint64 end = size - 22;  // we never write a zip comment
    if (end < 0 || u32(end) != 0x06054b50) {
        return false;
    }
    int count = u16(end + 10);
    qint64 at = u32(end + 16);
    if (count > maxEntries) {
        return false;
    }
    entries.clear();
    for (int i = 0; i < count; ++i) {
        if (at + 46 > size || u32(at) != 0x02014b50 || u16(at + 10) != 0) {
            return false;
        }
        quint32 crc = u32(at + 16);
        qint64 length = u32(at + 20);
        int nameLength = u16(at + 28);
        qint64 local = u32(at + 42);
        if (at + 46 + nameLength > size || local + 30 > size) {
            return false;
        }
        QString name = QString::fromUtf8(data.mid(at + 46, nameLength));
        qint64 start = local + 30 + u16(local + 26) + u16(local + 28);
        if (start + length > size) {
            return false;
        }
        QByteArray content = data.mid(start, length);
        if (checksum(content) != crc) {
            return false;
        }
        entries.insert(name, content);
        at += 46 + nameLength + u16(at + 30) + u16(at + 32);
    }
    return true;
}
