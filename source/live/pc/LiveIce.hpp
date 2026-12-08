#pragma once

#include "LiveApi.hpp"

class QTcpSocket;
namespace PcNativeLive
{
QJsonArray AcceptedIceServers(const QJsonArray& servers);

// The caller owns the local socket throughout negotiation. Fallback is safe
// only before a game connection can have been attached at the remote host.
void StartIce(QObject* scope, Api& api, const QString& attemptId, const QJsonArray& stun, QTcpSocket* guest,
              quint16 hostPort, bool defer, std::function<void(bool)> failed, std::function<void()> connected = {},
              std::function<bool()> choose = {}, qint64 guestId = 0);
}
