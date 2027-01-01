#pragma once

#include <QByteArray>
#include <QMap>
#include <QString>

// A small zip reader and writer. Entries are stored uncompressed, which is
// fine here because PNG tiles are already compressed.
namespace zip {

using Entries = QMap<QString, QByteArray>;

bool write(const QString &path, const Entries &entries);
// Returns false for a missing, damaged or oversized file.
bool read(const QString &path, Entries &entries);

}  // namespace zip
