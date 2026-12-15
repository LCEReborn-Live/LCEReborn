#ifndef LAUNCHER_MACKEYCHAIN_HPP
#define LAUNCHER_MACKEYCHAIN_HPP

#include <QByteArray>
#include <QString>

bool MacKeychain(const QString& operation, const QString& key, QByteArray& token);

#endif
