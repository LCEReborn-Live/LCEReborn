#pragma once

#include "LiveWorlds.hpp"
#include <QSet>

namespace PcNativeLive
{
class LiveProfile : public QObject
{
public:
    LiveProfile(Api& api, QDir root, QString uuid, Worlds* worlds, QObject* parent);

private:
    void Tick();
    void Social(int group);
    void Action();
    void Achievements();
    void Profile();
    void Leaderboard();
    void Submit();
    void Presence();
    void Avatar();
    void FetchFace(const QJsonObject& user);
    Api& api;
    QDir root, dir;
    QString uuid;
    Worlds* worlds;
    QTimer timer;
    unsigned ticks = 0;
    bool fetching = false, actionBusy = false, syncBusy = false, queryBusy = false, submitBusy = false;
    bool profileBusy = false, avatarBusy = false, seenOnce = false, wasActive = false;
    qint64 sequence = 0, profileDue = 0, submitDue = 0;
    QString shownProfile;
    QByteArray uploaded;
    bool avatarSent = false;
    QSet<QString> seen;
    QList<QByteArray> events;
    QList<QJsonObject> rows, pending;
    QHash<qint64, QString> names, faceVersions;
    QHash<qint64, qint64> faceDue;
};
}
