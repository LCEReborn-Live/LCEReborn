#pragma once

#include "LiveApi.hpp"
#include <QHash>
#include <QTcpServer>
#include <QTimer>

namespace PcNativeLive
{
class WorldHost;
class Worlds : public QObject
{
public:
    Worlds(Api& api, QDir directory, QString username, QString route, QObject* parent);
    void Refresh();
    void Close(std::function<void()> done);
    quint16 Port(qint64 owner) const;

private:
    void UpdateWorld();
    void PublishDirectory(const QJsonArray& rows);
    Api& mApi;
    QDir mDirectory;
    QString mUsername, mRoute;
    QByteArray mWorld;
    WorldHost* mHost = nullptr;
    QTimer mTimer;
    QHash<qint64, QTcpServer*> mListeners;
    QHash<qint64, QJsonObject> mListings;
    bool mFetching = false;
};
}
