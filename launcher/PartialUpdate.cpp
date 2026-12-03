#include "PartialUpdate.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QtEndian>
#include <zlib.h>

#ifdef Q_OS_WIN
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#else
#include <cstdio>
#include <unistd.h>
#endif

#include <stdexcept>

namespace PartialUpdate
{
namespace
{
constexpr qsizetype Chunk = 1024 * 1024;

[[noreturn]] void Fail(const QString& text)
{
    throw std::runtime_error(text.toStdString());
}

void CheckName(const QString& name)
{
    static const QRegularExpression invalid(R"([\x00-\x1f<>:"\\|?*])");
    static const QRegularExpression reserved(QString::fromUtf8(u8"^(con|prn|aux|nul|com[1-9¹²³]|lpt[1-9¹²³])$"),
                                              QRegularExpression::CaseInsensitiveOption);
    const auto parts = name.split('/');
    for (const QString& part : parts)
        if (part.isEmpty() || part.endsWith('.') || part.endsWith(' ') || invalid.match(part).hasMatch()
            || reserved.match(part.section('.', 0, 0).trimmed()).hasMatch())
            Fail("Unsafe update path: " + name);
}

void CheckManaged(const QString& name)
{
    CheckName(name);
    static const QSet<QString> protectedNames{"saves", "worlds", "profiles", "logs", "crash-reports", "screenshots",
                                              "shaderpacks", "launcher_profiles.json", "launcher.ini",
                                              "launcher-instance.lock", ManifestName};
    const QString top = name.section('/', 0, 0).toLower();
    if (protectedNames.contains(top) || top.startsWith("unins") || top.startsWith(".lce-"))
        Fail("Personal or reserved update path: " + name);
}

QJsonObject Object(const QByteArray& raw)
{
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
        Fail("Invalid update metadata.");
    return doc.object();
}

bool Matches(const QString& path, const File& expected)
{
    QFile file(path);
    if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly) || file.size() != expected.size)
        return false;
#ifdef Q_OS_LINUX
    if (file.permissions().testFlag(QFileDevice::ExeOwner) != expected.executable)
        return false;
#endif
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return hash.addData(&file) && hash.result().toHex() == expected.hash;
}

void Save(const QString& path, const QByteArray& bytes)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        Fail("Could not save update state: " + path);
}

void Copy(const QString& source, const QString& destination)
{
    if (!QDir().mkpath(QFileInfo(destination).absolutePath()) || !QFile::copy(source, destination))
        Fail("Could not stage " + source);
}

#ifdef Q_OS_WIN
QString WinPath(const QString& path)
{
    const QString native = QDir::toNativeSeparators(path);
    if (native.startsWith("\\\\?\\"))
        return native;
    if (native.startsWith("\\\\"))
        return "\\\\?\\UNC\\" + native.mid(2);
    return "\\\\?\\" + native;
}
#endif

void Replace(const QString& source, const QString& destination, bool overwrite = true)
{
#ifdef Q_OS_WIN
    if (!QDir().mkpath(QFileInfo(destination).absolutePath())
        || !MoveFileExW(reinterpret_cast<LPCWSTR>(WinPath(source).utf16()),
                        reinterpret_cast<LPCWSTR>(WinPath(destination).utf16()),
                        MOVEFILE_WRITE_THROUGH | (overwrite ? MOVEFILE_REPLACE_EXISTING : 0)))
        Fail("Could not replace " + destination + " (Windows error " + QString::number(GetLastError()) + ").");
#else
    if (!QDir().mkpath(QFileInfo(destination).absolutePath()))
        Fail("Could not create the folder for " + destination);
    const auto from = QFile::encodeName(source);
    const auto to = QFile::encodeName(destination);
    const int result = overwrite ? ::rename(from.constData(), to.constData()) : ::link(from.constData(), to.constData());
    if (result != 0)
        Fail("Could not replace " + destination);
#endif
}

void Remove(const QString& path)
{
    if (QFileInfo::exists(path) && !QFile::remove(path))
        Fail("Could not remove " + path);
}

QByteArray Exact(QFile& file, qsizetype size)
{
    const QByteArray data = file.read(size);
    if (data.size() != size)
        Fail("Update package is truncated.");
    return data;
}

quint32 Count(QFile& file)
{
    return qFromBigEndian<quint32>(Exact(file, 4).constData());
}

QStringList Names(const QJsonValue& value)
{
    if (!value.isArray())
        Fail("Missing file list in the update.");
    QStringList result;
    QSet<QString> seen;
    for (const auto& entry : value.toArray())
    {
        const QString name = entry.toString();
        CheckManaged(name);
        if (seen.contains(name))
            Fail("Duplicate file in the update: " + name);
        seen.insert(name);
        result.append(name);
    }
    return result;
}

void CheckList(QStringList actual, QStringList expected)
{
    actual.sort(Qt::CaseSensitive);
    expected.sort(Qt::CaseSensitive);
    if (actual != expected)
        Fail("Archive operations do not match the two install manifests.");
}

void Extract(QFile& archive, const QString& destination, const File& expected)
{
    if (!QDir().mkpath(QFileInfo(destination).absolutePath()))
        Fail("Could not create a staging directory.");
    QFile file(destination);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        Fail("Could not stage " + destination);
    for (qint64 remaining = expected.size; remaining > 0;)
    {
        const quint32 length = Count(archive);
        const quint32 wanted = quint32(qMin<qint64>(remaining, Chunk));
        if (length == 0 || length > Chunk + 4096)
            Fail("Invalid compressed chunk size.");
        // Allocate a bounded destination so malformed streams cannot grow it.
        const QByteArray stream = Exact(archive, length);
        QByteArray payload(wanted, Qt::Uninitialized);
        unsigned long plain = wanted;
        if (uncompress(reinterpret_cast<Bytef*>(payload.data()), &plain,
                       reinterpret_cast<const Bytef*>(stream.constData()), length) != Z_OK
            || plain != wanted || file.write(payload) != wanted)
            Fail("Could not extract a verified update chunk.");
        remaining -= wanted;
    }
#ifdef Q_OS_LINUX
    auto permissions = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther;
    if (expected.executable)
        permissions |= QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther;
    if (!file.setPermissions(permissions))
        Fail("Could not set the staged file permissions: " + destination);
    if (!file.flush() || ::fsync(file.handle()) != 0)
        Fail("Could not save the staged file: " + destination);
#endif
    file.close();
    if (!Matches(destination, expected))
        Fail("Staged file checksum mismatch: " + destination);
}

void Clean(const QString& root, const QString& stage)
{
    // Once the journal has been removed, a leftover private staging directory
    // is harmless. Never remove a directory redirected outside this root.
    Remove(SafePath(root, JournalName));
    if (QFileInfo(stage).isDir())
    {
        QDirIterator entries(stage, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                             QDirIterator::Subdirectories);
        while (entries.hasNext())
        {
            const QString path = entries.next();
#ifdef Q_OS_WIN
            if (GetFileAttributesW(reinterpret_cast<LPCWSTR>(WinPath(path).utf16())) & FILE_ATTRIBUTE_REPARSE_POINT)
#else
            if (QFileInfo(path).isSymLink())
#endif
                return;
        }
        QDir(stage).removeRecursively();
    }
}
}

QByteArray Hash(const QByteArray& data)
{
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
}

QByteArray ReadMetadata(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > MetadataLimit)
        Fail("Could not read update metadata: " + path);
    return Exact(file, qsizetype(file.size()));
}

bool ValidHash(const QByteArray& value)
{
    static const QRegularExpression hex("^[a-f0-9]{64}$");
    return hex.match(QString::fromLatin1(value)).hasMatch();
}

QString SafePath(const QString& root, const QString& relative)
{
    CheckName(relative);
    QString path = QDir::cleanPath(QDir::fromNativeSeparators(root));
    for (const QString& part : relative.split('/'))
    {
        if (!path.endsWith('/'))
            path += '/';
        path += part;
#ifdef Q_OS_WIN
        const DWORD attributes = GetFileAttributesW(reinterpret_cast<LPCWSTR>(WinPath(path).utf16()));
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
            Fail("Update path contains a link or junction: " + relative);
        if (attributes == INVALID_FILE_ATTRIBUTES && GetLastError() != ERROR_FILE_NOT_FOUND
            && GetLastError() != ERROR_PATH_NOT_FOUND)
            Fail("Cannot access update path: " + relative);
#else
        if (QFileInfo(path).isSymLink())
            Fail("Update path contains a symbolic link: " + relative);
#endif
    }
    return path;
}

static State ParseState(const QByteArray& raw, bool requirePrograms)
{
    const QJsonObject doc = Object(raw);
    const QString version = doc.value("version").toString();
    if (raw.size() > MetadataLimit || doc.value("schema").toInt() != 1 || doc.value("platform") != Platform
        || doc.value("architecture") != Architecture || version.isEmpty() || doc.value("build").toString().isEmpty())
        Fail("The install manifest is for a different platform or architecture.");
    State result{raw, version, {}};
    const QJsonObject files = doc.value("files").toObject();
    QMap<QString, QString> paths;
    for (auto it = files.constBegin(); it != files.constEnd(); ++it)
    {
        const QString name = it.key();
        CheckManaged(name);
        QString prefix;
        for (const QString& part : name.split('/'))
        {
            if (!prefix.isEmpty()) prefix += '/';
            prefix += part;
            const QString key = prefix.toCaseFolded();
            if ((paths.contains(key) && paths.value(key) != prefix) || (prefix != name && files.contains(prefix)))
                Fail("Conflicting manifest paths: " + prefix);
            paths.insert(key, prefix);
        }
        const QJsonObject file = it.value().toObject();
        const qint64 size = file.value("bytes").toInteger(-1);
        const auto hash = file.value("sha256").toString().toLatin1();
        if (!ValidHash(hash) || size < 0 || size >= (1LL << 50))
            Fail("Invalid fingerprint for " + name);
#ifdef Q_OS_LINUX
        if (!file.value("executable").isBool())
            Fail("Missing executable permissions for " + name);
        result.files.insert(name, {size, hash, file.value("executable").toBool()});
#else
        result.files.insert(name, {size, hash});
#endif
    }
    if (!requirePrograms)
        return result;
#ifdef Q_OS_LINUX
    for (const QString& required : QStringList{"LCEReborn", "LCERebornLauncher"})
        if (!result.files.contains(required) || !result.files.value(required).executable)
            Fail("Missing executable program in the install manifest: " + required);
#else
    for (const QString& required : QStringList{"LCEReborn.exe", "LCERebornLauncher.exe", "LCERebornUpdateHelper.exe",
                                               "Qt6Core.dll"})
        if (!result.files.contains(required))
            Fail("Missing required program in the install manifest: " + required);
#endif
    return result;
}

State ParseState(const QByteArray& raw)
{
    return ParseState(raw, true);
}

void Verify(const QString& root, const State& state)
{
    for (auto it = state.files.cbegin(); it != state.files.cend(); ++it)
        if (!Matches(SafePath(root, it.key()), it.value()))
            Fail("Missing or modified managed file: " + it.key());
}

Plan BuildPlan(const QString& root, const State& base, const State& target)
{
    Plan plan;
    const auto reserve = [&plan](qint64 size) {
        if (size > (1LL << 50) - plan.stagingBytes)
            Fail("The update staging size is not supported.");
        plan.stagingBytes += size;
    };
    // The launcher and the recovery helper need to start while a transaction is
    // pending. Replacing their Qt loader dependencies needs a full installer.
    for (const State* state : {&base, &target})
    {
        for (auto it = state->files.cbegin(); it != state->files.cend(); ++it)
        {
            const QString path = it.key().toLower();
#ifdef Q_OS_LINUX
            const bool startup = path.startsWith("lib/") || path.startsWith("plugins/platforms/") || path == "qt.conf";
#else
            const bool startup = (path.startsWith("qt6") && path.endsWith(".dll")) || path.startsWith("platforms/");
#endif
            if (startup
                && (!base.files.contains(it.key()) || !target.files.contains(it.key())
                    || !(base.files.value(it.key()) == target.files.value(it.key()))))
                Fail("This release changes the launcher's Qt startup runtime. A full update is required.");
        }
    }
    QSet<QString> oldNames;
    for (auto it = base.files.cbegin(); it != base.files.cend(); ++it)
    {
        oldNames.insert(it.key().toCaseFolded());
        if (!target.files.contains(it.key()))
        {
            plan.remove.append(it.key());
            reserve(it.value().size);
        }
    }
    for (auto it = target.files.cbegin(); it != target.files.cend(); ++it)
    {
        const auto previous = base.files.constFind(it.key());
        if (previous == base.files.cend())
        {
            const QString path = SafePath(root, it.key());
            QString parent = it.key();
            for (qsizetype separator = parent.lastIndexOf('/'); separator >= 0; separator = parent.lastIndexOf('/'))
            {
                parent.truncate(separator);
                const QFileInfo folder(QDir(root).filePath(parent));
                if (folder.exists() && !folder.isDir())
                    Fail("A file prevents creating a managed folder: " + parent);
            }
            if (oldNames.contains(it.key().toCaseFolded()) || QFileInfo::exists(path))
                Fail("An existing file conflicts with the update: " + it.key());
            plan.add.append(it.key());
            reserve(it.value().size);
        }
        else if (!(previous.value() == it.value()))
        {
            plan.replace.append(it.key());
            reserve(it.value().size + previous.value().size);
        }
    }
    return plan;
}

static void InstallStaged(const QString& root, const State& base, const State& target, const Plan& plan,
                          const QStringList& writes, QTemporaryDir& staging, bool portable)
{
    for (const auto& name : plan.replace + plan.remove)
        Copy(SafePath(root, name), SafePath(staging.path(), "old/" + name));
    for (const auto& name : plan.replace + plan.remove)
        if (!Matches(SafePath(staging.path(), "old/" + name), base.files.value(name)))
            Fail("Could not verify rollback copy of " + name);
    VerifyProcessesClosed(root);

    const QString journalPath = SafePath(root, JournalName);
    const QJsonObject journal{{"directory", QFileInfo(staging.path()).fileName()},
                              {"base", QString::fromLatin1(base.raw.toBase64())},
                              {"target", QString::fromLatin1(target.raw.toBase64())},
                              {"portable", portable}};
    Save(journalPath, QJsonDocument(journal).toJson(QJsonDocument::Compact));
    staging.setAutoRemove(false);
    try
    {
        for (const auto& name : writes)
        {
            const QString path = SafePath(root, name);
            const auto previous = base.files.constFind(name);
            if (previous != base.files.end() && !Matches(path, *previous))
                Fail("A managed file changed while staging: " + name);
            Replace(SafePath(staging.path(), "new/" + name), path, previous != base.files.end());
        }
        for (const auto& name : plan.remove)
        {
            const QString path = SafePath(root, name);
            if (!Matches(path, base.files.value(name)))
                Fail("A managed file changed while staging: " + name);
            Remove(path);
        }
        Verify(root, target);
        Save(SafePath(root, ManifestName), target.raw);
        UpdateInstalledVersion(root, target.version);
        Clean(root, staging.path());
    }
    catch (...)
    {
        Recover(root);
        throw;
    }
}

void Apply(const QString& root, const QString& package, const QByteArray& digest,
           const QByteArray& baseId, const QByteArray& targetId)
{
    const State base = ParseState(ReadMetadata(SafePath(root, ManifestName)));
    if (Hash(base.raw) == targetId)
    {
        Verify(root, base);
        return;
    }
    if (Hash(base.raw) != baseId)
        Fail("This package does not support the installed build.");

    QFile archive(package);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!archive.open(QIODevice::ReadOnly) || !hash.addData(&archive) || hash.result().toHex() != digest
        || !archive.seek(0) || Exact(archive, 8) != "LCEUPD1\n")
        Fail("Update package is missing, incomplete, or has an invalid SHA-256.");
    const quint32 headerLength = Count(archive);
    if (headerLength == 0 || headerLength > MetadataLimit)
        Fail("Invalid update header size.");
    const QJsonObject header = Object(Exact(archive, headerLength));
    const State target = ParseState(QByteArray::fromBase64(header.value("target").toString().toLatin1(),
                                                           QByteArray::AbortOnBase64DecodingErrors));
    if (header.value("base").toString().toLatin1() != baseId || Hash(target.raw) != targetId)
        Fail("Package metadata does not match this release.");
    Verify(root, base);
    const Plan plan = BuildPlan(root, base, target);
    const auto writes = Names(header.value("write"));
    CheckList(writes, plan.add + plan.replace);
    CheckList(Names(header.value("remove")), plan.remove);
    const QStorageInfo storage(root);
    if (!storage.isValid() || storage.bytesAvailable() < plan.stagingBytes + 8 * 1024 * 1024)
        Fail("There is not enough space to stage the update and its rollback.");

    QTemporaryDir staging(QDir(root).filePath(".lce-txn-XXXXXX"));
    if (!staging.isValid())
        Fail("Cannot create a staging directory in this installation.");
    for (const auto& name : writes)
        Extract(archive, SafePath(staging.path(), "new/" + name), target.files.value(name));
    if (!archive.atEnd())
        Fail("Unexpected data at the end of the update package.");
    InstallStaged(root, base, target, plan, writes, staging, false);
}

void ApplyPortable(const QString& root, const QString& package, const QByteArray& digest, const QString& version)
{
    VerifyProcessesClosed(root);
    SafePath(root, ManifestName);
    QFile archive(package);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!archive.open(QIODevice::ReadOnly) || !hash.addData(&archive) || hash.result().toHex() != digest)
        Fail("The full update archive has an invalid SHA-256.");
    archive.close();

    QTemporaryDir staging(QDir(root).filePath(".lce-txn-XXXXXX"));
    const QString staged = QDir(staging.path()).filePath("new");
    if (!staging.isValid() || !QDir().mkpath(staged))
        Fail("Cannot create a staging directory in this installation.");
    QStringList arguments{"-xf", package, "-C", staged};
#ifdef Q_OS_WIN
    wchar_t systemPath[MAX_PATH];
    const UINT length = GetSystemDirectoryW(systemPath, MAX_PATH);
    if (!length || length >= MAX_PATH)
        Fail("Could not locate the Windows system archive tool.");
    const QString tar = QDir(QString::fromWCharArray(systemPath, length)).filePath("tar.exe");
#else
    const QString tar = QStandardPaths::findExecutable("tar");
    arguments.append("--strip-components=1");
#endif
    QProcess unpack;
    unpack.start(tar, arguments);
    if (!unpack.waitForStarted() || !unpack.waitForFinished(10 * 60 * 1000)
        || unpack.exitStatus() != QProcess::NormalExit || unpack.exitCode() != 0)
        Fail("Could not unpack the full update archive: " + QString::fromLocal8Bit(unpack.readAllStandardError()));

    const State target = ParseState(ReadMetadata(SafePath(staged, ManifestName)));
    if (target.version != version)
        Fail("The archive contains a different release.");
    Verify(staged, target);

    // Use the actual contents as rollback data. A missing or modified file is
    // precisely what can make a full update necessary.
    QJsonObject files;
    Plan plan;
    for (auto it = target.files.cbegin(); it != target.files.cend(); ++it)
    {
        const QString path = SafePath(root, it.key());
        if (!QFileInfo::exists(path))
        {
            plan.add.append(it.key());
            continue;
        }
        QFile file(path);
        QCryptographicHash current(QCryptographicHash::Sha256);
        if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly) || !current.addData(&file))
            Fail("Could not read the installed file: " + it.key());
        const File previous{file.size(), current.result().toHex(), file.permissions().testFlag(QFileDevice::ExeOwner)};
        files.insert(it.key(), QJsonObject{{"bytes", previous.size}, {"sha256", QString::fromLatin1(previous.hash)},
                                          {"executable", previous.executable}});
#ifdef Q_OS_WIN
        if (previous.size != it->size || previous.hash != it->hash)
#else
        if (!(previous == it.value()))
#endif
            plan.replace.append(it.key());
    }
    QJsonObject snapshot = Object(target.raw);
    snapshot.insert("files", files);
    const State base = ParseState(QJsonDocument(snapshot).toJson(QJsonDocument::Compact), false);
    InstallStaged(root, base, target, plan, plan.add + plan.replace, staging, true);
}

void Recover(const QString& root)
{
    const QString journalPath = SafePath(root, JournalName);
    if (!QFileInfo::exists(journalPath))
        return;
    QFile file(journalPath);
    if (!file.open(QIODevice::ReadOnly) || file.size() > MetadataLimit * 3)
        Fail("Cannot read the interrupted update journal.");
    const auto journal = Object(file.readAll());
    file.close();
    const QString directory = journal.value("directory").toString();
    static const QRegularExpression stageName("^\\.lce-txn-[A-Za-z0-9]{6}$");
    if (!stageName.match(directory).hasMatch())
        Fail("Invalid interrupted update staging directory.");
    const QString staging = SafePath(root, directory);
    const bool portable = journal.value("portable").toBool();
    const State base = ParseState(QByteArray::fromBase64(journal.value("base").toString().toLatin1()), !portable);
    const State target = ParseState(QByteArray::fromBase64(journal.value("target").toString().toLatin1()));
    const QString installed = SafePath(root, ManifestName);
    bool committed = QFileInfo(installed).size() == target.raw.size() && ReadMetadata(installed) == target.raw;
    if (committed && portable)
    {
        // A same-version repair may have started with this manifest already present.
        for (auto it = target.files.cbegin(); it != target.files.cend(); ++it)
        {
            if (!Matches(SafePath(root, it.key()), it.value()))
            {
                committed = false;
                break;
            }
        }
    }
    if (committed)
    {
        Verify(root, target);
        UpdateInstalledVersion(root, target.version);
    }
    else
    {
        if (!portable && ReadMetadata(installed) != base.raw)
            Fail("The interrupted update does not match the installed manifest.");
        for (auto it = target.files.cbegin(); it != target.files.cend(); ++it)
        {
            if (base.files.contains(it.key()))
                continue;
            const QString path = SafePath(root, it.key());
            if (QFileInfo::exists(path) && !Matches(path, it.value()))
                Fail("Cannot roll back a file changed by another program: " + it.key());
            Remove(path);
        }
        for (auto it = base.files.cbegin(); it != base.files.cend(); ++it)
        {
            const QString path = SafePath(root, it.key());
            if (Matches(path, it.value()))
                continue;
            const auto next = target.files.constFind(it.key());
            if (QFileInfo::exists(path) && (next == target.files.cend() || !Matches(path, next.value())))
                Fail("Cannot roll back a file changed by another program: " + it.key());
            const QString backup = SafePath(staging, "old/" + it.key());
            if (!Matches(backup, it.value()))
                Fail("No verified rollback copy for " + it.key());
            // Atomic rename makes each restoration retryable. Once it has moved,
            // the verified destination is used by the next recovery attempt.
            Replace(backup, path);
        }
        Verify(root, base);
        if (!portable)
            UpdateInstalledVersion(root, base.version);
    }
    Clean(root, staging);
}

void VerifyProcessesClosed(const QString& root)
{
    QString prefix = QDir(root).absolutePath();
    if (!prefix.endsWith('/'))
        prefix += '/';
#ifdef Q_OS_WIN
    const HANDLE processes = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (processes == INVALID_HANDLE_VALUE)
        Fail("Cannot check for running game or Live processes.");
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    QString active;
    for (BOOL more = Process32FirstW(processes, &entry); more; more = Process32NextW(processes, &entry))
    {
        const QString name = QString::fromWCharArray(entry.szExeFile).toLower();
        if (entry.th32ProcessID == GetCurrentProcessId()
            || (!name.startsWith("lcereborn") && name != "node.exe"))
            continue;
        const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
        if (!process)
            continue;
        wchar_t buffer[32768];
        DWORD length = DWORD(std::size(buffer));
        if (QueryFullProcessImageNameW(process, 0, buffer, &length))
        {
            const auto path = QDir::fromNativeSeparators(QString::fromWCharArray(buffer, length));
            if (path.startsWith(prefix, Qt::CaseInsensitive))
                active = name;
        }
        CloseHandle(process);
        if (!active.isEmpty())
            break;
    }
    CloseHandle(processes);
    if (!active.isEmpty())
        Fail("Close " + active + " in this installation before updating.");
#else
    const QDir proc("/proc");
    for (const auto& entry : proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
    {
        bool isPid = false;
        const auto pid = entry.toLongLong(&isPid);
        if (!isPid || pid == getpid())
            continue;
        const QString executable = QFileInfo(proc.filePath(entry + "/exe")).symLinkTarget();
        if (executable.startsWith(prefix))
            Fail("Close " + QFileInfo(executable).fileName() + " in this installation before updating.");
    }
#endif
}

#ifdef Q_OS_WIN
QString InstalledRegistryKey(const QString& root)
{
    const QString key = "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
    QSettings uninstall(key, QSettings::Registry64Format);
    for (const auto& entry : uninstall.childGroups())
    {
        if (!entry.endsWith("_is1", Qt::CaseInsensitive))
            continue;
        uninstall.beginGroup(entry);
        const QString location = QFileInfo(uninstall.value("InstallLocation",
                                        uninstall.value("Inno Setup: App Path")).toString()).canonicalFilePath();
        const QString name = uninstall.value("DisplayName").toString();
        uninstall.endGroup();
        if ((name == "LCEReborn Live" || name.startsWith("LCEReborn Live "))
            && location.compare(root, Qt::CaseInsensitive) == 0)
            return key + '\\' + entry;
    }
    return {};
}

void UpdateInstalledVersion(const QString& root, const QString& version)
{
    const QString key = InstalledRegistryKey(root);
    if (!key.isEmpty())
    {
        QSettings uninstall(key, QSettings::Registry64Format);
        const QString previous = uninstall.value("DisplayVersion").toString();
        const QString desired = version.startsWith('v') ? version.mid(1) : version;
        const QString display = uninstall.value("DisplayName").toString();
        if (!previous.isEmpty() && display.endsWith(' ' + previous))
            uninstall.setValue("DisplayName", display.chopped(previous.size()) + desired);
        uninstall.setValue("DisplayVersion", desired);
        uninstall.sync();
        if (uninstall.status() != QSettings::NoError)
            Fail("Windows could not record the installed version.");
    }
}

bool StartHelper(const QString& root, const QStringList& arguments, const QString& package)
{
    QTemporaryDir directory;
    if (!directory.isValid())
        return false;
    const QString name = "LCERebornUpdateHelper.exe";
    const QString helper = directory.filePath(name);
    const QString bundled = ":/updater/" + name;
    const QString source = QFile::exists(bundled) ? bundled : QDir(root).filePath(name);
    if (!QFile::copy(source, helper)
        || !QFile::copy(QDir(root).filePath("Qt6Core.dll"), directory.filePath("Qt6Core.dll")))
        return false;
    QStringList args = arguments;
    if (!package.isEmpty())
        args.append(package);
    if (!QProcess::startDetached(helper, args, directory.path()))
        return false;
    directory.setAutoRemove(false);
    return true;
}
#else
void UpdateInstalledVersion(const QString&, const QString&) {}
#endif
}
