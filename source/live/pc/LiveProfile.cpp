#include "LiveProfile.hpp"

#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QtEndian>
#include <algorithm>
#include <memory>

namespace PcNativeLive
{
namespace
{
const QStringList boards{"traveling", "mining", "farming", "kills"};
constexpr int columns[]{4, 7, 6, 7};
qint64 Now()
{
    return QDateTime::currentMSecsSinceEpoch();
}
bool Ok(int status)
{
    return status >= 200 && status < 300;
}
QByteArray Field(QString value)
{
    return value.left(96).replace(QRegularExpression("[\\r\\n\\t]"), " ").toUtf8();
}
bool UserName(const QString& name)
{
    static const QRegularExpression valid("^[A-Za-z0-9_]{3,20}\\z");
    return valid.match(name).hasMatch();
}
bool Unlocked(const QJsonObject& data, QSet<int>& result)
{
    if (data.value("catalog") != "lce-wiiu-v1" || !data.value("unlocked").isArray())
        return false;
    const auto items = data.value("unlocked").toArray();
    if (items.size() > 93)
        return false;
    for (const auto& item : items)
    {
        int id = item.toObject().value("id").toInt(-1);
        if (id < 0 || id > 96)
            return false;
        result.insert(id);
    }
    return true;
}
QByteArray Ids(const QSet<int>& ids)
{
    auto sorted = ids.values();
    std::sort(sorted.begin(), sorted.end());
    QList<QByteArray> items;
    for (int id : sorted)
        items.append(QByteArray::number(id));
    return items.join(',');
}
bool Png(const QByteArray& bytes, bool avatar)
{
    if (bytes.size() < 33 || bytes.size() > (avatar ? 8192 : 524288)
        || !bytes.startsWith(QByteArray::fromHex("89504e470d0a1a0a")))
        return false;
    const auto width = qFromBigEndian<quint32>(bytes.constData() + 16);
    const auto height = qFromBigEndian<quint32>(bytes.constData() + 20);
    if (!avatar)
        return width == 64 && (height == 32 || height == 64);
    if (width != 32 || height != 32)
        return false;
    for (int off = 8; off + 12 <= bytes.size();)
    {
        const auto size = qFromBigEndian<quint32>(bytes.constData() + off);
        if (size > bytes.size() - off - 12)
            break;
        if (bytes.mid(off + 4, 4) == "tEXt" && bytes.mid(off + 8, size) == QByteArray("LCE Avatar\0Front", 16))
            return true;
        off += 12 + int(size);
    }
    return false;
}
}

LiveProfile::LiveProfile(Api& api, QDir root, QString uuid, Worlds* worlds, QObject* parent)
    : QObject(parent),
      api(api),
      root(root),
      dir(root.filePath("accounts/" + uuid)),
      uuid(std::move(uuid)),
      worlds(worlds)
{
    dir.mkpath(".");
    sequence = Now();
    connect(&timer, &QTimer::timeout, this, [this] {
        Tick();
    });
    timer.start(250);
    Tick();
}

void LiveProfile::Tick()
{
    Action();
    Leaderboard();
    Submit();
    Profile();
    if (ticks % 8 == 0)
    {
        if (!fetching)
        {
            fetching = true;
            pending.clear();
            Social(0);
        }
        Achievements();
        Avatar();
    }
    if (ticks++ % 60 == 0)
        Presence();
}

void LiveProfile::Social(int group)
{
    static const QStringList paths{"/friends", "/friends/requests", "/friends/requests/sent", "/game-invites"};
    static const QStringList keys{"friends", "incoming", "sent", "invitations"};
    api.Call(this, "GET", paths[group], {}, [this, group](int status, const QJsonObject& r) {
        if (!Ok(status) || !r.value(keys[group]).isArray())
        {
            fetching = false;
            Write(dir, "social-status.tsv",
                  "error\t" + QByteArray::number(Now()) + "\tLive is unavailable. Retrying...");
            return;
        }
        int count = 0;
        for (const auto& item : r.value(keys[group]).toArray())
        {
            if (++count > 50)
                break;
            auto row = item.toObject();
            if (group == 3)
            {
                row.insert("id", row.value("owner_id"));
                row.insert("username", row.value("owner"));
                row.insert("online", true);
            }
            if (row.value("id").toInteger() <= 0 || !UserName(row.value("username").toString()))
                continue;
            row.insert("kind", QString("FRSI").mid(group, 1));
            pending.append(row);
        }
        if (group < 3)
        {
            Social(group + 1);
            return;
        }
        rows = pending;
        names.clear();
        QSet<QString> snapshot;
        QList<QByteArray> lines;
        for (const auto& row : rows)
        {
            const auto id = row.value("id").toInteger();
            const auto username = row.value("username").toString();
            const auto kind = row.value("kind").toString();
            if (kind == "F")
                names.insert(id, username);
            FetchFace(row);
            const auto rev = faceVersions.value(id, "0").toLatin1();
            lines.append(
                QList<QByteArray>{kind.toLatin1(), QByteArray::number(id), username.toUtf8(),
                                  row.value("online").toBool() ? "1" : "0", Field(row.value("presence").toString()),
                                  Field(row.value("activity").toString()), rev, worlds && worlds->Port(id) ? "1" : "0",
                                  Field(row.value("name").toString()), Field(row.value("platform").toString())}
                    .join('\t'));
            if (kind == "R" || kind == "I")
            {
                const auto key = kind + QString::number(id) + ":" + row.value("expires_at").toString();
                snapshot.insert(key);
                if (seenOnce && !seen.contains(key))
                    events.append(QList<QByteArray>{QByteArray::number(++sequence), kind.toLatin1(),
                                                    QByteArray::number(id), username.toUtf8(), rev}
                                      .join('\t'));
            }
        }
        while (events.size() > 32)
            events.removeFirst();
        seen = std::move(snapshot);
        seenOnce = true;
        fetching = false;
        Write(dir, "social-events.tsv", events.join('\n'));
        Write(dir, "social.tsv", lines.join('\n'));
        Write(dir, "social-status.tsv", "ok\t" + QByteArray::number(Now()) + "\t");
    });
}

void LiveProfile::FetchFace(const QJsonObject& user)
{
    const auto id = user.value("id").toInteger();
    if (faceDue.value(id) > Now())
        return;
    faceDue[id] = Now() + 60000;
    const QString file = QString("friend-%1.skin.png").arg(id);
    const QString path = QString("/users/%1/").arg(id);
    const auto loadSkin = [this, id, file, path, user] {
        api.Bytes(this, "GET", path + "skin", {}, {},
                  [this, id, file, user](int status, const QByteArray& bytes, const QByteArray& type) {
                      if (status == 404)
                      {
                          dir.remove(file);
                          faceVersions.remove(id);
                      }
                      if (Ok(status) && type.startsWith("image/png") && Png(bytes, false) && Write(dir, file, bytes))
                          faceVersions[id] = QString::number(
                              qMax<qint64>(1, user.value("cosmetics_updated_at").toInteger()));
                  });
    };
    if (!user.value("avatar_updated_at").toInteger())
    {
        loadSkin();
        return;
    }
    api.Bytes(this, "GET", path + "avatar", {}, {},
              [this, id, file, user, loadSkin](int status, const QByteArray& bytes, const QByteArray& type) {
                  if (Ok(status) && type.startsWith("image/png") && Png(bytes, true) && Write(dir, file, bytes))
                      faceVersions[id] = "p" + QString::number(user.value("avatar_updated_at").toInteger());
                  else
                      loadSkin();
              });
}

void LiveProfile::Action()
{
    if (actionBusy)
        return;
    auto cmd = Read(dir, "social-action.tsv", 256).trimmed().split('\t');
    if (cmd.size() != 3 || !dir.remove("social-action.tsv"))
        return;
    const auto rid = cmd[0], op = cmd[1], target = cmd[2];
    if (!rid.toULongLong())
        return;
    bool numeric = false;
    const auto id = target.toLongLong(&numeric);
    if (op == "N" ? !UserName(QString::fromUtf8(target)) : !numeric || id <= 0)
        return;
    auto finish = [this, rid](bool ok) {
        actionBusy = false;
        Write(dir, "social-result.tsv", rid + (ok ? "\tok\tDone" : "\terror\tRequest failed."));
    };
    if (op == "J")
    {
        int port = worlds ? worlds->Port(id) : 0;
        finish(port && Write(root, "join.txt", QByteArray::number(port)));
        return;
    }
    QByteArray method = "DELETE";
    QString path;
    QJsonObject body;
    if (op == "N")
    {
        method = "POST";
        path = "/friends/requests";
        body.insert("username", QString::fromUtf8(target));
    }
    else if (op == "V" && names.contains(id))
    {
        method = "POST";
        path = "/servers/mine/invites";
        body.insert("username", names[id]);
    }
    else if (op == "A")
    {
        method = "POST";
        path = QString("/friends/requests/%1/accept").arg(id);
    }
    else if (op == "D")
        path = QString("/friends/requests/%1").arg(id);
    else if (op == "C")
        path = QString("/friends/requests/sent/%1").arg(id);
    else if (op == "X")
        path = QString("/game-invites/%1").arg(id);
    else
    {
        finish(false);
        return;
    }
    actionBusy = true;
    api.Call(this, method, path, body, [finish](int status, const QJsonObject&) {
        finish(Ok(status));
    });
}

void LiveProfile::Achievements()
{
    if (syncBusy)
        return;
    syncBusy = true;
    api.Call(this, "GET", "/me/achievements", {}, [this](int status, const QJsonObject& r) {
        syncBusy = false;
        QSet<int> remote;
        if (!Ok(status) || !Unlocked(r, remote))
            return;
        auto all = remote;
        for (const auto& item : Read(dir, "achievements.txt").trimmed().split(','))
        {
            if (item.isEmpty())
                continue;
            bool ok = false;
            int id = item.toInt(&ok);
            if (!ok || id < 0 || id > 96)
                return;
            all.insert(id);
        }
        auto ids = Ids(all);
        Write(dir, "achievements-cloud.txt", ids.isEmpty() ? ids : ids + '\n');
        if (all == remote)
            return;
        QJsonArray values;
        for (auto id : all)
            values.append(id);
        syncBusy = true;
        api.Call(this, "PUT", "/me/achievements", {{"catalog", "lce-wiiu-v1"}, {"unlocked", values}},
                 [this](int, const QJsonObject&) {
                     syncBusy = false;
                 });
    });
}

void LiveProfile::Profile()
{
    const auto id = Read(dir, "social-profile.txt", 32).trimmed().toLongLong();
    const auto key = QString::number(id);
    if (id <= 0 || profileBusy || (key == shownProfile && Now() < profileDue))
        return;
    profileBusy = true;
    api.Call(this, "GET", "/users/" + key + "/achievements", {}, [this, key](int status, const QJsonObject& r) {
        profileBusy = false;
        shownProfile = key;
        profileDue = Now() + 30000;
        QSet<int> ids;
        Write(dir, "social-profile.tsv",
              key.toLatin1() + (Ok(status) && Unlocked(r, ids) ? "\tok\t" + Ids(ids) : "\terror\t"));
    });
}

void LiveProfile::Avatar()
{
    if (avatarBusy || !dir.exists("local-avatar.png"))
        return;
    auto bytes = Read(dir, "local-avatar.png", 8192);
    if ((bytes.isEmpty() && QFileInfo(dir.filePath("local-avatar.png")).size() != 0)
        || (avatarSent && uploaded == bytes))
        return;
    avatarBusy = true;
    api.Bytes(this, bytes.isEmpty() ? "DELETE" : "PUT", "/me/avatar", bytes, "image/png",
              [this, bytes](int status, const QByteArray&, const QByteArray&) {
                  avatarBusy = false;
                  if (Ok(status))
                  {
                      uploaded = bytes;
                      avatarSent = true;
                  }
              });
}

void LiveProfile::Presence()
{
    const bool active = worlds || Read(root, "active-players.txt").split('\n').contains(uuid.toLatin1());
    if (!active && !wasActive)
        return;
    const auto activity = QJsonDocument::fromJson(Read(root, "presence.json")).object().value("activity").toString();
    const bool mini = active && QStringList{"battle", "tumble", "glide", "build"}.contains(activity);
    api.Call(this, "POST", "/presence",
             {{"status", active ? mini ? "minigame" : "game" : "launcher"}, {"activity", mini ? activity : QString()}},
             [this, active](int status, const QJsonObject&) {
                 if (Ok(status))
                     wasActive = active;
             });
}

void LiveProfile::Leaderboard()
{
    if (queryBusy)
        return;
    const auto fields = Read(dir, "leaderboard.request", 256).trimmed().split('\t');
    if (fields.size() != 5 || !dir.remove("leaderboard.request") || !fields[0].toULongLong())
        return;
    const auto id = fields[0];
    bool ok = false;
    int board = fields[1].toInt(&ok);
    const int start = fields[3].toInt(), count = fields[4].toInt();
    const auto filter = fields[2];
    auto fail = [this, id] {
        Write(dir, "leaderboard.response", id + "\t-1\t0\n");
    };
    if (!ok || board < 0 || board >= boards.size() || start < 1 || count < 1 || count > 50
        || (filter != "overall" && filter != "mine" && filter != "friends"))
    {
        fail();
        return;
    }
    queryBusy = true;
    api.Call(this, "GET",
             QString("/leaderboards?board=%1&filter=%2&start=%3&count=%4")
                 .arg(boards[board], QString::fromLatin1(filter))
                 .arg(start)
                 .arg(count),
             {}, [this, id, board, fail](int status, const QJsonObject& r) {
                 queryBusy = false;
                 if (!Ok(status) || !r.value("rows").isArray())
                 {
                     fail();
                     return;
                 }
                 QList<QByteArray> lines;
                 const auto rows = r.value("rows").toArray();
                 lines.append(id + '\t' + QByteArray::number(r.value("total").toInteger()) + '\t'
                              + QByteArray::number(rows.size()));
                 for (const auto& entry : rows)
                 {
                     const auto row = entry.toObject();
                     const auto values = row.value("values").toArray();
                     if (values.size() != columns[board] || !UserName(row.value("username").toString()))
                     {
                         fail();
                         return;
                     }
                     QList<QByteArray> line{QByteArray::number(row.value("rank").toInteger()),
                                            row.value("username").toString().toLatin1(),
                                            QByteArray::number(row.value("user_id").toInteger())};
                     for (const auto& value : values)
                     {
                         if (value.toInteger(-1) < 0)
                         {
                             fail();
                             return;
                         }
                         line.append(QByteArray::number(value.toInteger()));
                     }
                     lines.append(line.join('\t'));
                 }
                 Write(dir, "leaderboard.response", lines.join('\n') + '\n');
             });
}

void LiveProfile::Submit()
{
    if (submitBusy || Now() < submitDue)
        return;
    submitDue = Now() + 1000;
    const auto files = dir.entryList({"leaderboard-submit-*-*.tsv"}, QDir::Files, QDir::Name);
    if (files.isEmpty())
        return;
    const auto file = files.front();
    const auto rows = Read(dir, file).trimmed().split('\n');
    QList<QPair<QString, QJsonArray> > requests;
    for (const auto& row : rows)
    {
        const auto fields = row.split('\t');
        bool ok = false;
        const int b = fields.front().toInt(&ok);
        if (!ok || b < 0 || b >= boards.size() || fields.size() != 1 + columns[b])
            return;
        QJsonArray values;
        for (int i = 1; i < fields.size(); ++i)
        {
            auto value = fields[i].toLongLong(&ok);
            if (!ok || value < 0)
                return;
            values.append(value);
        }
        requests.append({boards[b], values});
    }
    auto remaining = std::make_shared<int>(requests.size());
    auto complete = std::make_shared<bool>(true);
    submitBusy = true;
    for (const auto& request : requests)
    {
        api.Call(this, "POST", "/leaderboards/" + request.first, {{"values", request.second}},
                 [this, remaining, complete, file](int status, const QJsonObject&) {
                     *complete &= Ok(status);
                     if (--*remaining)
                         return;
                     if (*complete)
                         dir.remove(file);
                     else
                         submitDue = Now() + 5000;
                     submitBusy = false;
                 });
    }
}
}
