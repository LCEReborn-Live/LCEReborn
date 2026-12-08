#include "LiveWorlds.hpp"
#include "LiveIce.hpp"
#include "LiveMapping.hpp"
#include "LiveReport.hpp"

#include <QJsonDocument>
#include <QPointer>
#include <QRegularExpression>
#include <QSslSocket>

namespace PcNativeLive
{
namespace
{
constexpr int BufferSize = 256 * 1024;

bool Hex(const QString& value, int length)
{
    static const QRegularExpression hex("^[0-9a-f]+\\z");
    return value.size() == length && hex.match(value).hasMatch();
}

void Pipe(QObject* scope, QTcpSocket* a, QTcpSocket* b, Report* report = nullptr)
{
    auto forward = [scope, report](QTcpSocket* from, QTcpSocket* to, bool up) {
        auto pump = [from, to, report, up] {
            const auto budget = BufferSize - to->bytesToWrite();
            if (budget > 0 && from->bytesAvailable())
            {
                auto size = to->write(from->read(budget));
                if (size > 0 && report)
                    report->Bytes(up ? size : 0, up ? 0 : size);
            }
            if (from->state() == QAbstractSocket::UnconnectedState && !from->bytesAvailable()
                && to->state() == QAbstractSocket::ConnectedState)
                to->disconnectFromHost();
        };
        from->setReadBufferSize(BufferSize);
        QObject::connect(from, &QTcpSocket::readyRead, scope, pump);
        QObject::connect(to, &QTcpSocket::bytesWritten, scope, pump);
        QObject::connect(from, &QTcpSocket::disconnected, scope, pump);
        pump();
    };
    forward(a, b, true);
    forward(b, a, false);
    auto close = [scope, a, b, report] {
        if (a->state() == QAbstractSocket::UnconnectedState && b->state() == QAbstractSocket::UnconnectedState)
        {
            if (report)
                report->Close();
            scope->deleteLater();
        }
    };
    QObject::connect(a, &QTcpSocket::disconnected, scope, close);
    QObject::connect(b, &QTcpSocket::disconnected, scope, close);
}

void Dial(QObject* scope, const QString& address, int port, bool tls, std::function<void(QTcpSocket*)> done)
{
    if (address.isEmpty() || port < 1 || port > 65535)
    {
        done(nullptr);
        return;
    }
    auto* socket = new QSslSocket(scope);
    socket->setReadBufferSize(BufferSize);
    auto* deadline = new QTimer(socket);
    auto finish = [socket, deadline, done = std::move(done)](bool success) {
        if (!deadline->isActive())
            return;
        deadline->stop();
        if (!success)
        {
            socket->abort();
            socket->deleteLater();
        }
        done(success ? socket : nullptr);
    };
    // A non-repeating timer becomes inactive before its timeout signal.
    deadline->setSingleShot(false);
    QObject::connect(deadline, &QTimer::timeout, socket, [finish] {
        finish(false);
    });
    QObject::connect(socket, &QTcpSocket::errorOccurred, socket, [finish] {
        finish(false);
    });
    deadline->start(3500);
    if (tls)
    {
        QObject::connect(socket, &QSslSocket::encrypted, socket, [finish] {
            finish(true);
        });
        socket->connectToHostEncrypted(address, port);
    }
    else
    {
        QObject::connect(socket, &QTcpSocket::connected, socket, [finish] {
            finish(true);
        });
        socket->connectToHost(address, port);
    }
}

class DirectClient : public QObject
{
public:
    DirectClient(Api& api, QTcpSocket* client, quint16 port, QObject* parent)
        : QObject(parent),
          api(api),
          client(client),
          port(port)
    {
        client->setParent(this);
        client->setReadBufferSize(BufferSize);
        connect(client, &QTcpSocket::readyRead, this, [this] {
            ReadHello();
        });
        connect(client, &QTcpSocket::disconnected, this, [this] {
            if (!joined)
                deleteLater();
        });
        QTimer::singleShot(8000, this, [this] {
            if (!joined)
                deleteLater();
        });
        ReadHello();
    }

private:
    void ReadHello()
    {
        if (waitingCommit)
        {
            if (!client->bytesAvailable())
                return;
            waitingCommit = false;
            if (client->read(1) == QByteArray(1, 1))
                Attach();
            else
                deleteLater();
            return;
        }
        if (requested)
            return;
        if (!client->canReadLine())
        {
            if (client->bytesAvailable() > 1024)
                deleteLater();
            return;
        }
        requested = true;
        auto hello = QJsonDocument::fromJson(client->readLine(1025)).object();
        const auto ticket = hello.value("ticket").toString();
        if (!Hex(ticket, 64))
        {
            deleteLater();
            return;
        }
        purpose = hello.value("purpose").toString();
        if (purpose != "game" && purpose != "probe")
            purpose = "unknown";
        ready = hello.value("ready").toInt() == 1;
        const bool defer = ready && hello.value("route_commit").toInt() == 1;
        api.Call(
            this, "POST", "/join-tickets/consume", {{"ticket", ticket}},
            [this, defer](int status, const QJsonObject& r) {
                if (status != 200 || !r.value("ok").toBool() || client->state() != QTcpSocket::ConnectedState)
                {
                    deleteLater();
                    return;
                }
                guestId = r.value("guest_id").toInteger();
                if (defer)
                {
                    waitingCommit = true;
                    client->write(Line({{"ready", true}, {"route_commit", 1}}));
                    ReadHello();
                }
                else
                    Attach();
            },
            3000);
    }
    void Attach()
    {
        Dial(this, "127.0.0.1", port, false, [this](QTcpSocket* game) {
            if (!game || client->state() != QTcpSocket::ConnectedState)
            {
                deleteLater();
                return;
            }
            if (ready)
                client->write(Line({{"ready", true}}));
            joined = true;
            Pipe(this, client, game, new Report(api, this, "direct_tcp", {}, guestId, purpose));
        });
    }
    Api& api;
    QTcpSocket* client;
    quint16 port;
    QString purpose;
    qint64 guestId = 0;
    bool requested = false, ready = false, waitingCommit = false, joined = false;
};

class Join : public QObject
{
public:
    Join(Api& api, QTcpSocket* client, QJsonObject listing, QString route, QObject* parent)
        : QObject(parent),
          api(api),
          client(client),
          listing(std::move(listing)),
          route(std::move(route))
    {
        client->setParent(this);
        client->setReadBufferSize(BufferSize);
        connect(client, &QTcpSocket::disconnected, this, [this] {
            if (!active)
                deleteLater();
        });
        connect(client, &QTcpSocket::readyRead, this, [this] {
            Start();
        });
        QTimer::singleShot(250, this, [this] {
            Start();
        });
    }

private:
    bool Ticketed() const
    {
        const auto field = listing.value("direct_ticketed");
        return field.toBool() || field.toInt() == 1;
    }
    void Start()
    {
        if (started)
            return;
        started = true;
        const auto first = client->peek(1);
        purpose = first == QByteArray(1, char(0xfa))   ? "probe"
                  : first == QByteArray(1, char(0xfe)) ? "game"
                                                       : "unknown";
        if (purpose == "probe")
            route.clear();
        parallel = purpose != "probe" && (route.isEmpty() || route == "auto") && Ticketed()
                   && !listing.value("direct").toObject().isEmpty()
                   && listing.value("p2p").toObject().value("route_commit").toInt() == 1;
        if (parallel)
        {
            tcpScope = new QObject(this);
            iceScope = new QObject(this);
            Tcp(false);
            Ice();
            return;
        }
        if (route == "relay")
            Tcp(true);
        else if (route == "ice" || listing.value("direct").toObject().isEmpty())
            Ice();
        else
            Tcp(false);
    }
    bool Choose(bool tcp)
    {
        if (!parallel)
            return true;
        if (chosen)
            return chosenTcp == tcp;
        chosen = true;
        chosenTcp = tcp;
        (tcp ? iceScope : tcpScope)->deleteLater();
        return true;
    }

    void Lost(bool tcp)
    {
        if (chosen)
        {
            if (chosenTcp == tcp)
                deleteLater();
            return;
        }
        (tcp ? tcpLost : iceLost) = true;
        if (tcpLost && iceLost && !relayStarted)
        {
            relayStarted = true;
            Tcp(true);
        }
    }
    void Ice()
    {
        api.Trace("route_started", "direct_p2p");
        const auto capability = listing.value("p2p").toObject();
        if (route == "tcp" || capability.value("version").toInt() != 1)
        {
            Fallback();
            return;
        }
        QJsonObject request{{"version", 1}, {"host_id", capability.value("host_id")}};
        if (capability.value("route_commit").toInt() == 1)
            request.insert("route_commit", 1);
        api.Call(
            parallel ? iceScope : this, "POST", OwnerPath() + "/p2p", request,
            [this](int status, const QJsonObject& attempt) {
                const auto id = attempt.value("id").toString();
                if (status < 200 || status >= 300 || !Hex(id, 32))
                {
                    Fallback();
                    return;
                }
                if (parallel && attempt.value("route_commit").toInt() != 1)
                {
                    Fallback();
                    return;
                }
                StartIce(
                    parallel ? iceScope : this, api, id, attempt.value("ice_servers").toArray(), client, 0,
                    attempt.value("route_commit").toInt() == 1,
                    [this](bool retry) {
                        if (parallel && chosen && chosenTcp)
                            return;
                        if (retry && !active)
                            Fallback();
                        else
                            deleteLater();
                    },
                    [this] {
                        active = true;
                        api.Trace("route_connected", "direct_p2p");
                    },
                    [this] {
                        return Choose(false);
                    });
            },
            3500);
    }
    void Fallback()
    {
        if (parallel)
        {
            Lost(false);
            return;
        }
        if (route == "ice" || route == "tcp")
            deleteLater();
        else
            Tcp(true);
    }
    QString OwnerPath() const { return "/servers/" + QString::number(listing.value("owner_id").toInteger()); }

    void Tcp(bool relay)
    {
        api.Trace("route_started", relay ? "relay" : "direct_tcp");
        const auto endpoint = listing.value(relay ? "relay" : "direct").toObject();
        auto next = [this, relay] {
            api.Trace("route_failed", relay ? "relay" : "direct_tcp");
            if (relay)
                deleteLater();
            else if (parallel)
                Lost(true);
            else
                Ice();
        };
        if (endpoint.isEmpty())
        {
            next();
            return;
        }
        auto dial = [this, endpoint, relay, next](const QString& ticket) {
            Dial(parallel && !relay ? tcpScope : this, endpoint.value("address").toString(),
                 endpoint.value("port").toInt(), endpoint.value("tls").toBool(),
                 [this, ticket, relay, next](QTcpSocket* upstream) {
                     if (!upstream)
                     {
                         next();
                         return;
                     }
                     const bool ready = !relay && !ticket.isEmpty()
                                        && listing.value("p2p").toObject().value("version").toInt() == 1;
                     if (!ticket.isEmpty())
                     {
                         QJsonObject hello{{"ticket", ticket}, {"purpose", purpose}};
                         if (ready)
                             hello.insert("ready", 1);
                         if (ready && parallel)
                             hello.insert("route_commit", 1);
                         if (relay)
                             hello.insert("fallback_reason", "direct_unavailable");
                         upstream->write(Line(hello));
                     }
                     if (!ready)
                     {
                         active = true;
                         api.Trace("route_connected", relay ? "relay" : "direct_tcp");
                         Pipe(this, client, upstream);
                         return;
                     }
                     auto* wait = new QObject(upstream);
                     auto* deadline = new QTimer(wait);
                     deadline->start(4000);
                     auto failed = [this, upstream, wait, deadline, next] {
                         if (!deadline->isActive())
                             return;
                         deadline->stop();
                         QObject::disconnect(upstream, nullptr, wait, nullptr);
                         upstream->abort();
                         wait->deleteLater();
                         // After a non-deferred hello or COMMIT the host may already have attached the game.
                         if (parallel && !chosen)
                             next();
                         else if (!parallel || chosenTcp)
                             deleteLater();
                     };
                     connect(deadline, &QTimer::timeout, wait, failed);
                     connect(upstream, &QTcpSocket::disconnected, wait, failed);
                     connect(upstream, &QTcpSocket::readyRead, wait, [this, upstream, wait, deadline, failed] {
                         if (!upstream->canReadLine())
                         {
                             if (upstream->bytesAvailable() > 1024)
                                 failed();
                             return;
                         }
                         const auto confirmation = QJsonDocument::fromJson(upstream->readLine(1025)).object();
                         if (!confirmation.value("ready").toBool())
                         {
                             failed();
                             return;
                         }
                         if (parallel)
                         {
                             if (!Choose(true))
                                 return;
                             if (confirmation.value("route_commit").toInt() == 1)
                             {
                                 upstream->write(QByteArray(1, 1));
                                 return;
                             }
                         }
                         deadline->stop();
                         QObject::disconnect(upstream, nullptr, wait, nullptr);
                         wait->deleteLater();
                         active = true;
                         api.Trace("route_connected", "direct_tcp");
                         Pipe(this, client, upstream);
                     });
                 });
        };
        if (!relay && !Ticketed())
        {
            dial({});
            return;
        }
        api.Call(parallel && !relay ? tcpScope : this, "POST", OwnerPath() + "/join-ticket", {},
                 [dial, next](int status, const QJsonObject& result) {
                     auto ticket = result.value("ticket").toString();
                     if (status == 201 && Hex(ticket, 64))
                         dial(ticket);
                     else
                         next();
                 });
    }
    Api& api;
    QTcpSocket* client;
    QJsonObject listing;
    QString route, purpose;
    QObject* tcpScope = nullptr;
    QObject* iceScope = nullptr;
    bool parallel = false, chosen = false, chosenTcp = false, tcpLost = false, iceLost = false, relayStarted = false;
    bool started = false, active = false;
};
}

class WorldHost : public QObject
{
public:
    WorldHost(Api& api, quint16 port, QJsonObject metadata, QObject* parent)
        : QObject(parent),
          api(api),
          port(port),
          metadata(std::move(metadata))
    {
        if (direct.listen(api.Loopback() ? QHostAddress::LocalHost : QHostAddress::AnyIPv4, 0))
        {
            if (!api.Loopback())
                mapping = std::make_unique<Mapping>(direct.serverPort());
            connect(&direct, &QTcpServer::newConnection, this, [this] {
                while (auto* socket = direct.nextPendingConnection())
                {
                    if (directClients >= 64)
                    {
                        delete socket;
                        continue;
                    }
                    ++directClients;
                    auto* connection = new DirectClient(this->api, socket, this->port, this);
                    connect(connection, &QObject::destroyed, this, [this] {
                        --directClients;
                    });
                }
            });
            connect(&refresh, &QTimer::timeout, this, [this] {
                PublishDirect();
            });
            refresh.start(60000);
            QTimer::singleShot(3000, this, [this] {
                PublishDirect();
            });
        }
        Room();
        Register();
    }
    void Stop(std::function<void()> done)
    {
        auto roomId = room.value("id").toString();
        auto removeListing = [service = &api, done = std::move(done)](int, const QJsonObject&) {
            service->Call(
                service, "DELETE", "/servers/mine", {},
                [done](int, const QJsonObject&) {
                    done();
                },
                1500);
        };
        if (Hex(roomId, 24))
            api.Call(&api, "DELETE", "/relay/rooms/" + roomId, {}, std::move(removeListing), 1500);
        else
            removeListing(0, {});
    }

private:
    void PublishDirect()
    {
        if (!direct.isListening())
            return;
        const QString address = api.Loopback() ? "127.0.0.1" : mapping->Address();
        if (address.isEmpty())
            return;
        auto listing = metadata;
        listing.insert("address", address);
        listing.insert("port", int(direct.serverPort()));
        listing.insert("ticketed", true);
        api.Call(this, "PUT", "/servers/mine", listing, {});
    }
    void Room()
    {
        api.Call(this, "POST", "/relay/rooms", metadata, [this](int status, const QJsonObject& r) {
            if (status == 201 && Hex(r.value("id").toString(), 24) && Hex(r.value("secret").toString(), 64))
            {
                room = r;
                ConnectRelay();
                PublishDirect();
            }
            else
                QTimer::singleShot(15000, this, [this] {
                    Room();
                });
        });
    }
    void RelayDial(QObject* scope, std::function<void(QTcpSocket*)> done)
    {
        Dial(scope, room.value("address").toString(), room.value("control_port").toInt(), room.value("tls").toBool(),
             std::move(done));
    }
    QJsonObject Hello(const char* role) const
    {
        return {{"role", role}, {"room", room.value("id")}, {"secret", room.value("secret")}};
    }
    void ConnectRelay()
    {
        RelayDial(this, [this](QTcpSocket* control) {
            if (!control)
            {
                QTimer::singleShot(2000, this, [this] {
                    ConnectRelay();
                });
                return;
            }
            control->write(Line(Hello("host")));
            connect(control, &QTcpSocket::disconnected, this, [this, control] {
                control->deleteLater();
                QTimer::singleShot(2000, this, [this] {
                    ConnectRelay();
                });
            });
            connect(control, &QTcpSocket::readyRead, this, [this, control] {
                while (control->canReadLine())
                {
                    const auto reply = QJsonDocument::fromJson(control->readLine(4097)).object();
                    const auto join = reply.value("id").toString();
                    if (reply.value("type") != "join" || !Hex(join, 24))
                        continue;
                    auto* tunnel = new QObject(this);
                    const auto guest = reply.value("guest_id").toInteger();
                    const auto purpose = reply.value("purpose").toString();
                    Dial(tunnel, "127.0.0.1", port, false, [this, tunnel, join, guest, purpose](QTcpSocket* game) {
                        if (!game)
                        {
                            tunnel->deleteLater();
                            return;
                        }
                        RelayDial(tunnel, [this, tunnel, game, join, guest, purpose](QTcpSocket* socket) {
                            if (!socket)
                            {
                                tunnel->deleteLater();
                                return;
                            }
                            auto hello = Hello("data");
                            hello.insert("join", join);
                            socket->write(Line(hello));
                            Pipe(tunnel, socket, game, new Report(api, tunnel, "relay", join, guest, purpose));
                        });
                    });
                }
                if (control->bytesAvailable() > 4096)
                    control->abort();
            });
        });
    }

    void Register()
    {
        auto registration = metadata;
        registration.insert("version", 1);
        registration.insert("route_commit", 1);
        if (!hostId.isEmpty())
            registration.insert("host_id", hostId);
        api.Call(this, "PUT", "/p2p/host", registration, [this](int status, const QJsonObject& r) {
            if (status >= 200 && status < 300 && Hex(r.value("host_id").toString(), 32))
            {
                const bool fresh = hostId != r.value("host_id").toString();
                hostId = r.value("host_id").toString();
                stun = r.value("ice_servers").toArray();
                if (fresh)
                {
                    cursor = 0;
                    Offers(hostId);
                }
            }
            else if (status == 404)
                hostId.clear();
            QTimer::singleShot(hostId.isEmpty() ? 5000 : 18000, this, [this] {
                Register();
            });
        });
    }

    void Offers(const QString& generation)
    {
        api.Call(
            this, "GET", "/p2p/host/offers?host_id=" + generation + "&wait=15000&after=" + QString::number(cursor), {},
            [this, generation](int status, const QJsonObject& r) {
                if (generation != hostId)
                    return;
                if (status == 200)
                {
                    for (const auto& value : r.value("offers").toArray())
                    {
                        const auto offer = value.toObject();
                        if (offer.value("seq").toInteger() <= cursor)
                            continue;
                        cursor = offer.value("seq").toInteger();
                        const auto id = offer.value("id").toString();
                        if (Hex(id, 32))
                            StartIce(this, api, id, stun, nullptr, port, offer.value("route_commit").toInt() == 1, {},
                                     {}, {}, offer.value("guest_id").toInteger());
                    }
                    cursor = qMax(cursor, r.value("cursor").toInteger());
                }
                QTimer::singleShot(status == 200 ? 0 : 1000, this, [this, generation] {
                    if (generation == hostId)
                        Offers(generation);
                });
            },
            18000);
    }
    Api& api;
    quint16 port;
    QTcpServer direct;
    QTimer refresh;
    std::unique_ptr<Mapping> mapping;
    int directClients = 0;
    QJsonObject metadata, room;
    QJsonArray stun;
    QString hostId;
    qint64 cursor = 0;
};

Worlds::Worlds(Api& api, QDir directory, QString username, QString route, QObject* parent)
    : QObject(parent),
      mApi(api),
      mDirectory(std::move(directory)),
      mUsername(std::move(username)),
      mRoute(std::move(route))
{
    connect(&mTimer, &QTimer::timeout, this, [this] {
        Refresh();
    });
    mTimer.start(2000);
    Refresh();
}

void Worlds::UpdateWorld()
{
    const auto world = Read(mDirectory, "world.txt", 128).trimmed();
    if (world == mWorld)
        return;
    if (mHost)
    {
        auto* old = mHost;
        mHost = nullptr;
        mWorld = "closing";
        QPointer<Worlds> self(this);
        old->Stop([self] {
            if (self)
            {
                self->mWorld.clear();
                self->UpdateWorld();
            }
        });
        delete old;
        return;
    }
    if (mWorld == "closing")
        return;
    mWorld = world;
    const auto f = world.split('\t');
    if (f.size() < 3 || f[0] != "1" || !f[1].toUShort())
        return;
    QJsonObject match;
    if (f.size() == 7 && f[2] == "0" && f[3] == "1" && f[4].toInt() >= 1 && f[4].toInt() <= 4)
    {
        QJsonArray filters;
        for (int i = 0; i < 2; ++i)
            if (f[5 + i].toInt() > 0)
                filters.append(QJsonObject{{"id", i}, {"value", f[5 + i].toInt()}});
        match = {{"enabled", true}, {"mini_game_id", f[4].toInt()}, {"filters", filters}};
    }
    mHost = new WorldHost(mApi, f[1].toUShort(),
                          {{"name", (mUsername + "'s world").left(64)},
                           {"visibility", f[2] == "1"       ? "invite_only"
                                          : match.isEmpty() ? "friends"
                                                            : "public"},
                           {"matchmaking", match}},
                          this);
}

void Worlds::Close(std::function<void()> done)
{
    mTimer.stop();
    if (!mHost)
    {
        done();
        return;
    }
    auto* host = mHost;
    mHost = nullptr;
    host->Stop(std::move(done));
    delete host;
}

void Worlds::Refresh()
{
    UpdateWorld();
    if (mFetching)
        return;
    mFetching = true;
    mApi.Call(this, "GET", "/servers", {}, [this](int status, const QJsonObject& r) {
        mFetching = false;
        if (status == 200 && r.value("servers").isArray())
            PublishDirectory(r.value("servers").toArray());
    });
}

quint16 Worlds::Port(qint64 owner) const
{
    auto* listener = mListeners.value(owner);
    return listener ? listener->serverPort() : 0;
}

void Worlds::PublishDirectory(const QJsonArray& rows)
{
    QByteArray servers;
    QJsonArray directory;
    QHash<qint64, QJsonObject> current;
    for (const auto& row : rows)
    {
        const auto listing = row.toObject();
        const auto owner = listing.value("owner").toString();
        const auto id = listing.value("owner_id").toInteger();
        if (id <= 0 || owner.isEmpty() || owner == mUsername || current.contains(id) || current.size() >= 128)
            continue;
        if (listing.value("direct").toObject().isEmpty() && listing.value("relay").toObject().isEmpty()
            && listing.value("p2p").toObject().isEmpty())
            continue;
        auto* listener = mListeners.value(id);
        if (!listener)
        {
            listener = new QTcpServer(this);
            if (!listener->listen(QHostAddress::LocalHost, 0))
            {
                delete listener;
                continue;
            }
            mListeners.insert(id, listener);
            connect(listener, &QTcpServer::newConnection, this, [this, listener, id] {
                while (auto* socket = listener->nextPendingConnection())
                    new Join(mApi, socket, mListings.value(id), mRoute, this);
            });
        }
        current.insert(id, listing);
        QString name = listing.value("name").toString(owner).left(96);
        name.replace(QRegularExpression("[\\t\\r\\n]"), " ");
        const auto match = listing.value("matchmaking").toObject();
        int filters[2]{};
        for (const auto& value : match.value("filters").toArray())
        {
            const auto filter = value.toObject();
            int key = filter.value("id").toInt(-1);
            if (key == 0 || key == 1)
                filters[key] = filter.value("value").toInt();
        }
        servers += QString("%1\t%2\t%3\t%4\t%5\t%6\n")
                       .arg(listener->serverPort())
                       .arg(name)
                       .arg(match.value("mini_game_id").toInt())
                       .arg(match.value("enabled").toBool() ? 1 : 0)
                       .arg(filters[0])
                       .arg(filters[1])
                       .toUtf8();
        directory.append(QJsonObject{{"owner", owner}, {"port", int(listener->serverPort())}});
    }
    for (auto id : mListeners.keys())
        if (!current.contains(id))
            delete mListeners.take(id);
    mListings = std::move(current);
    Write(mDirectory, "servers.txt", servers);
    Write(mDirectory, "directory.json", QJsonDocument(directory).toJson(QJsonDocument::Compact));
}
}
