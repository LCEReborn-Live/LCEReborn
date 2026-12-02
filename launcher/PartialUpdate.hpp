#ifndef LAUNCHER_PARTIALUPDATE_HPP
#define LAUNCHER_PARTIALUPDATE_HPP

#include <QByteArray>
#include <QMap>
#include <QStringList>

namespace PartialUpdate
{
inline constexpr const char* ManifestName = "lce-install.json";
inline constexpr const char* JournalName = ".lce-update.json";
inline constexpr const char* CatalogName = "LCE-Windows-Updates.json";
inline constexpr const char* ReleaseManifestName = "LCE-Windows-Install.json";
inline constexpr qint64 MetadataLimit = 16 * 1024 * 1024;

struct File
{
    qint64 size;
    QByteArray hash;
    bool operator==(const File& other) const { return size == other.size && hash == other.hash; }
};

struct State
{
    QByteArray raw;
    QString version;
    QMap<QString, File> files;
};

struct Plan
{
    QStringList add, replace, remove;
    qint64 stagingBytes = 0;
};

QByteArray Hash(const QByteArray& data);
QByteArray ReadMetadata(const QString& path);
bool ValidHash(const QByteArray& value);
QString SafePath(const QString& root, const QString& relative);
State ParseState(const QByteArray& raw);
void Verify(const QString& root, const State& state);
Plan BuildPlan(const QString& root, const State& base, const State& target);
void Apply(const QString& root, const QString& package, const QByteArray& digest,
           const QByteArray& baseId, const QByteArray& targetId);
void Recover(const QString& root);
void VerifyProcessesClosed(const QString& root);
QString InstalledRegistryKey(const QString& root);
void UpdateInstalledVersion(const QString& root, const QString& version);
bool StartHelper(const QString& root, const QStringList& arguments, const QString& package = {});
}

#endif
