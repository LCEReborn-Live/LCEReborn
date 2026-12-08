#pragma once

#include "LiveApi.hpp"
#include <QDateTime>
#include <QTimer>
#include <QUuid>

namespace PcNativeLive
{
class Report : public QObject
{
public:
    Report(Api& api, QObject* owner, const QString& route, const QString& id, qint64 guest, QString purpose)
        : QObject(owner),
          api(api),
          resource("/network/connections/" + (id.isEmpty() ? QUuid::createUuid().toString(QUuid::Id128) : id)),
          state{{"route", route},
                {"guest_id", guest > 0 ? QJsonValue(guest) : QJsonValue(QJsonValue::Null)},
                {"purpose", purpose == "game" || purpose == "probe" ? purpose : "unknown"},
                {"started_at", QDateTime::currentMSecsSinceEpoch()}}
    {
        connect(&timer, &QTimer::timeout, this, [this] {
            Publish(false);
        });
        timer.start(15000);
        Publish(false);
    }
    void Bytes(qint64 toGame, qint64 fromGame)
    {
        up += toGame;
        down += fromGame;
    }
    void Close()
    {
        if (!closed)
        {
            closed = true;
            timer.stop();
            Publish(true);
        }
    }

private:
    void Publish(bool closing)
    {
        state.insert("state", closing ? "closed" : "connected");
        state.insert("bytes_up", up);
        state.insert("bytes_down", down);
        api.Call(&api, "PUT", resource, state, {}, 3000);
    }
    Api& api;
    const QString resource;
    QJsonObject state;
    QTimer timer;
    qint64 up = 0, down = 0;
    bool closed = false;
};
}
