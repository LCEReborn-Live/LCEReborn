#pragma once

#include <QByteArray>
#include <QString>

QByteArray BuildLiveCosmeticPck(qint64 userId, const QString& username,
                               const QByteArray& skin, const QByteArray& cape);
