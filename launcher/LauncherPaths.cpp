#include "LauncherPaths.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
#include "PartialUpdate.hpp"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#endif

namespace LauncherPaths
{
QString InstallDir()
{
    return QDir(QCoreApplication::applicationDirPath()).absolutePath();
}

QString DataDir()
{
#if defined(Q_OS_WIN)
    return InstallDir();
#else
    // The Linux install folder can be read-only (an AppImage), so the data lives in the user's data folder.
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/LCEReborn").absolutePath();
#endif
}

QString AssetsDir()
{
    const QString bundled =
#if defined(Q_OS_MACOS)
        InstallDir() + "/../Resources/assets";
#else
        InstallDir() + "/assets";
#endif
    if (QFileInfo(bundled + "/Common/Media/MediaWiiU.arc").isFile())
        return bundled;
    return DataDir() + "/assets";
}

QString ResourcesDir()
{
#if defined(Q_OS_MACOS)
    return InstallDir() + "/../Resources/resources";
#else
    return InstallDir() + "/resources";
#endif
}

QString GameExecutable()
{
#if defined(Q_OS_WIN)
    return InstallDir() + "/LCEReborn.exe";
#else
    return InstallDir() + "/LCEReborn";
#endif
}

QString ProfilesFile()
{
    return DataDir() + "/launcher_profiles.json";
}

QString SettingsFile()
{
    return DataDir() + "/launcher.ini";
}

QString NewsCacheFile()
{
    return DataDir() + "/launcher_news.json";
}

#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
QString InstalledVersion()
{
    QFile file(QDir(InstallDir()).filePath(PartialUpdate::ManifestName));
    if (!file.open(QIODevice::ReadOnly) || file.size() > PartialUpdate::MetadataLimit)
        return {};
    const auto record = QJsonDocument::fromJson(file.readAll()).object();
    if (record.value("schema").toInt() != 1 || record.value("platform") != PartialUpdate::Platform
        || record.value("architecture") != PartialUpdate::Architecture)
        return {};
    return record.value("version").toString();
}
#endif

QString PreparedManifest()
{
    return AssetsDir() + "/.prepared.json";
}

QString ContentCheckFile()
{
    return AssetsDir() + "/Common/Media/MediaWiiU.arc";
}

bool RunsFromAppImage()
{
    return qEnvironmentVariableIsSet("APPIMAGE");
}
}
