#include "GameArchive.hpp"
#include "GameFiles.hpp"

#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QThread>
#include <memory>
#include <unzip.h>
#ifdef Q_OS_WIN
#include <iowin32.h>
#endif

namespace GameArchive
{
void CheckCancelled()
{
    if (QThread::currentThread()->isInterruptionRequested())
        throw QString("Cancelled.");
}

void CheckSpace(const QDir& folder, qint64 bytes)
{
    QStorageInfo storage(folder.absolutePath());
    if (!storage.isReady() || storage.bytesAvailable() < bytes + (256LL << 20))
        throw QString("There is not enough free disk space to prepare the game files.");
}

static bool SafeName(const QString& relative)
{
    static const QRegularExpression bad(R"([\\:\x00-\x1f\x7f])");
    static const QRegularExpression device(R"(^(con|prn|aux|nul|com[1-9]|lpt[1-9])(\.|$))",
                                           QRegularExpression::CaseInsensitiveOption);
    if (relative.size() > 1000 || relative.contains(bad))
        return false;
    for (const auto& part : relative.split('/'))
        if (part.isEmpty() || part.endsWith('.') || part.endsWith(' ') || part.contains(device))
            return false;
    return true;
}

static bool ValidDump(const QString& folder, int version)
{
    int actual = 0;
    QString error;
    const QFileInfo xml(folder + "/meta/meta.xml");
    return xml.isFile() && xml.size() <= 1024 * 1024
           && AssetPreparer::CheckDump(folder, version == 688, &actual, &error) && actual == version;
}

QString Extract(const QDir& folder, const QString& hash, qint64 unpacked, int version, const Progress& progress)
{
    const QDir ready(folder.filePath("unpacked"));
    QFile marker(folder.filePath("ready.json"));
    if (marker.open(QIODevice::ReadOnly))
    {
        const auto record = QJsonDocument::fromJson(marker.read(4096)).object();
        const auto root = record.value("root").toString();
        if (record.value("sha256").toString() == hash && (root.isEmpty() || SafeName(root))
            && ValidDump(ready.filePath(root), version))
            return ready.filePath(root);
        marker.close();
    }
    const QString archive = folder.filePath("archive.zip");
#ifdef Q_OS_WIN
    zlib_filefunc64_def io{};
    fill_win32_filefunc64W(&io);
    auto zip = unzOpen2_64(archive.utf16(), &io);
#else
    auto zip = unzOpen64(QFile::encodeName(archive).constData());
#endif
    if (!zip)
        throw QString("The downloaded ZIP cannot be opened.");
    std::unique_ptr<void, decltype(&unzClose)> closeZip(zip, unzClose);
    unz_global_info64 global{};
    if (unzGetGlobalInfo64(zip, &global) != UNZ_OK || !global.number_entry || global.number_entry > 100000)
        throw QString("Invalid number of ZIP entries.");
    CheckSpace(folder, unpacked * 2);
    QTemporaryDir temp(folder.filePath("unpacking-XXXXXX"));
    if (!temp.isValid())
        throw QString("Cannot create the extraction folder.");
    QSet<QString> seen;
    QString metadata;
    qint64 written = 0;
    QByteArray buffer(128 * 1024, Qt::Uninitialized);
    for (quint64 i = 0; i < global.number_entry; ++i)
    {
        CheckCancelled();
        if ((i ? unzGoToNextFile(zip) : unzGoToFirstFile(zip)) != UNZ_OK)
            throw QString("Invalid ZIP directory.");
        unz_file_info64 entry{};
        char name[4097]{};
        if (unzGetCurrentFileInfo64(zip, &entry, name, sizeof(name), nullptr, 0, nullptr, 0) != UNZ_OK
            || entry.size_filename >= sizeof(name))
            throw QString("Invalid ZIP entry.");
        QString relative = QString::fromUtf8(name, entry.size_filename);
        bool directory = relative.endsWith('/');
        if (directory)
            relative.chop(1);
        auto type = (entry.external_fa >> 16) & 0170000;
        if (!SafeName(relative) || seen.contains(relative.toCaseFolded()) || (entry.flag & 1)
            || (type && type != (directory ? 0040000 : 0100000))
            || (entry.compression_method != 0 && entry.compression_method != 8)
            || entry.uncompressed_size > quint64(unpacked - written))
            throw QString("Unsafe, duplicate or unsupported ZIP entry.");
        seen.insert(relative.toCaseFolded());
        const QString target = temp.filePath(relative);
        if (!QDir().mkpath(directory ? target : QFileInfo(target).absolutePath()))
            throw QString("Cannot create the game folder.");
        if (directory)
        {
            if (entry.uncompressed_size)
                throw QString("Invalid directory entry.");
            continue;
        }
        if (relative == "meta/meta.xml" || relative.endsWith("/meta/meta.xml"))
        {
            if (!metadata.isNull())
                throw QString("The ZIP contains more than one title.");
            metadata = relative.chopped(13);
            if (metadata.endsWith('/'))
                metadata.chop(1);
            if (entry.uncompressed_size > 1024 * 1024)
                throw QString("Invalid title metadata size.");
        }
        QFile out(target);
        if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly) || unzOpenCurrentFile(zip) != UNZ_OK)
            throw QString("Cannot open a file in the game archive.");
        qint64 count = 0;
        int n = 0;
        while ((n = unzReadCurrentFile(zip, buffer.data(), buffer.size())) > 0)
        {
            CheckCancelled();
            count += n;
            if (quint64(count) > entry.uncompressed_size || out.write(buffer.constData(), n) != n)
                throw QString("Cannot unpack the game file.");
            written += n;
            progress("Unpacking", written, unpacked);
        }
        if (n < 0 || quint64(count) != entry.uncompressed_size || unzCloseCurrentFile(zip) != UNZ_OK || !out.flush())
            throw QString("A file in the archive failed its integrity check.");
    }
    if (written != unpacked || metadata.isNull() || !ValidDump(temp.filePath(metadata), version))
        throw QString("The archive does not contain the expected game or update.");
    if (ready.exists() && !QDir(ready).removeRecursively())
        throw QString("Cannot replace the incomplete game cache.");
    if (!QDir().rename(temp.path(), ready.path()))
        throw QString("Cannot install the extracted files.");
    temp.setAutoRemove(false);
    QSaveFile saved(marker.fileName());
    auto record = QJsonDocument(QJsonObject{{"sha256", hash}, {"root", metadata}}).toJson();
    if (!saved.open(QIODevice::WriteOnly) || saved.write(record) != record.size() || !saved.commit())
        throw QString("Cannot record the extracted title.");
    return ready.filePath(metadata);
}
}
