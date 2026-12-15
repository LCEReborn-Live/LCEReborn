#ifndef LAUNCHER_MACUPDATER_HPP
#define LAUNCHER_MACUPDATER_HPP

#include <QString>

// Returns an actionable configuration/startup error, or an empty string.
QString MacCheckForUpdates();
bool MacUpdateInProgress();

#endif
