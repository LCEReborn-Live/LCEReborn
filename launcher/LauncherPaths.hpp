#ifndef LAUNCHER_LAUNCHERPATHS_HPP
#define LAUNCHER_LAUNCHERPATHS_HPP

#include <QString>

namespace LauncherPaths
{
QString InstallDir();
QString DataDir();
QString AssetsDir();
QString ResourcesDir();
QString GameExecutable();
QString ProfilesFile();
QString SettingsFile();
QString NetworkUrl();
QString AccountFile();
QString NewsCacheFile();
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
QString InstalledVersion();
#endif
QString PreparedManifest();
QString ContentCheckFile();
bool RunsFromAppImage();
}

#endif
