#pragma once

#include <QDir>
#include <QString>
#include <functional>

namespace GameArchive
{
using Progress = std::function<void(const QString&, qint64, qint64)>;
// Installer work runs on an interruptible worker thread. Failures carry a user-facing message.
void CheckCancelled();
void CheckSpace(const QDir& folder, qint64 bytes);
QString Extract(const QDir& folder, const QString& hash, qint64 unpacked, int version, const Progress& progress);
}
