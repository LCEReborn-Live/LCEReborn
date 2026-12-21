#include "LiveIce.hpp"
#include "LiveReport.hpp"

#include <QElapsedTimer>
#include <QJsonDocument>
#include <QPointer>
#include <QSet>
#include <QTcpSocket>
#include <QTimer>
#include <rtc/rtc.hpp>
#include <mutex>
#ifdef Q_OS_WIN
#include <winsock2.h>
#else
#include <sys/socket.h>
#endif

namespace PcNativeLive
{
namespace
{
constexpr int Window = 256 * 1024;
constexpr int Chunk = 16384;
constexpr char Label[] = "lcereborn-stream-v1";

struct Incoming
{
    std::mutex mutex;
    std::shared_ptr<rtc::DataChannel> channel;
};

}

QJsonArray AcceptedIceServers(const QJsonArray& servers)
{
    QJsonArray accepted;
    for (const auto& value : servers)
    {
        const auto url = value.toString();
        if (accepted.size() < 8 && url.startsWith("stun:") && url.size() <= 1024)
            accepted.append(url);
    }
    return accepted;
}

namespace
{
class Ice : public QObject
{
public:
    Ice(QObject* scope, Api& api, const QString& id, QTcpSocket* guest, quint16 port, bool defer,
        std::function<void(bool)> failed, std::function<void()> connected, std::function<bool()> choose, qint64 guestId)
        : QObject(scope),
          api(api),
          path("/p2p/" + id),
          local(guest),
          guest(guest != nullptr),
          port(port),
          defer(defer),
          failed(std::move(failed)),
          connected(std::move(connected)),
          choose(std::move(choose)),
          guestId(guestId)
    {
    }

    ~Ice() override
    {
        if (!released && (guest || !ready))
            Release();
    }

    void Start(const QJsonArray& stun)
    {
        try
        {
            rtc::Configuration config;
            config.disableAutoNegotiation = true;
            config.maxMessageSize = Chunk;
            const auto accepted = AcceptedIceServers(stun);
            api.Trace("ice_servers_received", "direct_p2p",
                      {{"received", stun.size()}, {"accepted", accepted.size()}});
            for (const auto& value : accepted)
                config.iceServers.emplace_back(value.toString().toStdString());
            pc = std::make_unique<rtc::PeerConnection>(config);
            api.Trace("ice_servers_applied", "direct_p2p", {{"accepted", int(config.iceServers.size())}});
            if (guest)
            {
                dc = pc->createDataChannel(Label);
                pc->setLocalDescription(rtc::Description::Type::Offer);
            }
            else
            {
                pc->onDataChannel([in = incoming](std::shared_ptr<rtc::DataChannel> channel) {
                    std::lock_guard<std::mutex> guard(in->mutex);
                    if (!in->channel && channel->label() == Label)
                        in->channel = std::move(channel);
                });
            }
            clock.start();
            connect(&timer, &QTimer::timeout, this, [this] {
                try
                {
                    Tick();
                }
                catch (const std::exception&)
                {
                    Fail();
                }
            });
            timer.start(10);
            Poll();
        }
        catch (const std::exception&)
        {
            Fail();
        }
    }

private:
    void Fail()
    {
        if (stopped)
            return;
        stopped = true;
        timer.stop();
        if (!ready || guest)
            Release();
        if (report)
            report->Close();
        if (ready && local)
            local->disconnectFromHost();
        deleteLater();
        if (failed)
            failed(!attached && !(guest && !defer && opened));
    }

    void Release()
    {
        if (released)
            return;
        released = true;
        api.Call(&api, "DELETE", path, {}, {}, 3000);
    }

    void Poll()
    {
        const QString role = guest ? "guest" : "host";
        api.Call(
            this, "GET", path + "/signals?role=" + role + "&wait=15000&after=" + QString::number(cursor), {},
            [this](int status, const QJsonObject& response) {
                if (stopped || ready)
                    return;
                // The guest deletes its signaling attempt once READY has arrived.
                if (status == 404 && dc && dc->isOpen())
                    return;
                if (status != 200)
                {
                    if (!status || status >= 500 || status == 409)
                        QTimer::singleShot(200, this, [this] {
                            if (!stopped && !ready)
                                Poll();
                        });
                    else
                        Fail();
                    return;
                }
                try
                {
                    for (const auto& value : response.value("messages").toArray())
                    {
                        const auto m = value.toObject();
                        if (m.value("seq").toInt() != ++cursor)
                        {
                            Fail();
                            return;
                        }
                        if (m.value("type") == "description")
                        {
                            const auto sdp = m.value("sdp").toString();
                            const auto type = m.value("description_type").toString();
                            if (sdp.size() > 12288 || type != (guest ? "answer" : "offer"))
                            {
                                Fail();
                                return;
                            }
                            pc->setRemoteDescription(rtc::Description(sdp.toStdString(), type.toStdString()));
                            if (!guest)
                                pc->setLocalDescription(rtc::Description::Type::Answer);
                        }
                        else if (m.value("type") == "candidate")
                        {
                            const auto c = m.value("candidate").toString();
                            if (c.size() > 2048 || c.contains(" typ relay"))
                            {
                                Fail();
                                return;
                            }
                            pc->addRemoteCandidate(
                                rtc::Candidate(c.toStdString(), m.value("mid").toString().toStdString()));
                        }
                        else
                        {
                            Fail();
                            return;
                        }
                    }
                    if (response.value("cursor").toInt(-1) != cursor)
                    {
                        Fail();
                        return;
                    }
                    Poll();
                }
                catch (const std::exception&)
                {
                    Fail();
                }
            },
            18000);
    }

    void Signal()
    {
        if (sending || ready)
            return;
        auto description = pc->localDescription();
        if (!description)
            return;
        const auto candidates = description->extractCandidates();
        QJsonObject message;
        QString candidateKey;
        if (sequence == 0)
        {
            message = {{"type", "description"},
                       {"description_type", guest ? "offer" : "answer"},
                       {"sdp", QString::fromStdString(std::string(*description))}};
        }
        else
        {
            for (const auto& c : candidates)
            {
                const auto candidate = QString::fromStdString(c.candidate());
                if (sent.contains(candidate))
                    continue;
                candidateKey = candidate;
                message = {{"type", "candidate"}, {"candidate", candidate}, {"mid", QString::fromStdString(c.mid())}};
                break;
            }
        }
        if (message.isEmpty())
            return;
        message.insert("seq", sequence + 1);
        sending = true;
        api.Call(
            this, "POST", path + "/signals", {{"role", guest ? "guest" : "host"}, {"messages", QJsonArray{message}}},
            [this, candidateKey](int status, const QJsonObject& r) {
                sending = false;
                if (stopped || ready)
                    return;
                if (status < 200 || status >= 300 || !r.value("ok").toBool()
                    || r.value("cursor").toInt() != sequence + 1)
                {
                    Fail();
                    return;
                }
                ++sequence;
                if (!candidateKey.isEmpty())
                    sent.insert(candidateKey);
            },
            3500);
    }

    void Control(const QJsonObject& obj) { dc->send(QJsonDocument(obj).toJson(QJsonDocument::Compact).toStdString()); }
    void App(const char* type) { Control({{"v", 1}, {"t", "app"}, {"data", QJsonObject{{"type", type}}}}); }

    void Tick()
    {
        if (stopped)
            return;
        if (!ready && clock.elapsed() > (guest ? 15000 : 22000))
        {
            const bool iceConnected = pc->iceState() == rtc::PeerConnection::IceState::Connected
                                      || pc->iceState() == rtc::PeerConnection::IceState::Completed;
            const char* phase = "signaling_timeout";
            if (opened)
                phase = "host_ready_timeout";
            else if (pc->state() == rtc::PeerConnection::State::Connected)
                phase = "datachannel_timeout";
            else if (iceConnected)
                phase = "dtls_timeout";
            else if (pc->remoteDescription())
                phase = "ice_timeout";
            api.Trace(phase, "direct_p2p");
            Fail();
            return;
        }
        if (pc->state() == rtc::PeerConnection::State::Failed || (dc && dc->isClosed()))
        {
            Fail();
            return;
        }
        Signal();
        if (!dc && !guest)
        {
            std::lock_guard<std::mutex> guard(incoming->mutex);
            dc = incoming->channel;
        }
        if (!dc || !dc->isOpen())
            return;
        if (!opened)
        {
            opened = true;
            api.Trace("datachannel_open", "direct_p2p");
            if (!guest && defer)
                App("prepared");
        }
        if (!guest && (!defer || committed) && !attached)
        {
            attached = true;
            local = new QTcpSocket(this);
            local->setReadBufferSize(Window);
            local->connectToHost(QHostAddress::LocalHost, port);
        }
        if (!guest && attached && !ready && local->state() == QAbstractSocket::ConnectedState)
        {
            report = new Report(api, this, "direct_p2p", path.mid(5), guestId, "unknown");
            App("ready");
            ready = true;
            if (connected)
                connected();
        }
        while (auto frame = dc->receive())
        {
            if (auto* bytes = std::get_if<rtc::binary>(&*frame))
            {
                const int size = int(bytes->size());
                if (!ready || !local || remoteFin || size > creditGiven || size > Chunk
                    || local->write(reinterpret_cast<const char*>(bytes->data()), size) != size)
                {
                    Fail();
                    return;
                }
                if (report)
                    report->Bytes(size, 0);
                creditGiven -= size;
            }
            else
            {
                const auto& text = std::get<std::string>(*frame);
                if (text.size() > 8192)
                {
                    Fail();
                    return;
                }
                const auto m = QJsonDocument::fromJson(QByteArray::fromStdString(text)).object();
                const auto t = m.value("t").toString();
                if (m.value("v").toInt() != 1)
                {
                    Fail();
                    return;
                }
                if (t == "credit")
                {
                    const int bytes = m.value("bytes").toInt();
                    if (bytes <= 0 || bytes > Window - creditReceived)
                    {
                        Fail();
                        return;
                    }
                    creditReceived += bytes;
                }
                else if (t == "app")
                {
                    const auto type = m.value("data").toObject().value("type").toString();
                    if (!guest && defer && type == "commit")
                        committed = true;
                    else if (guest && defer && type == "prepared" && !attached)
                    {
                        if (choose && !choose())
                        {
                            Fail();
                            return;
                        }
                        attached = true;
                        App("commit");
                    }
                    else if (guest && type == "ready" && !ready)
                    {
                        attached = ready = true;
                        Release();
                        if (connected)
                            connected();
                    }
                    else
                    {
                        Fail();
                        return;
                    }
                }
                else if (t == "fin")
                {
                    remoteFin = true;
                    clock.restart();
                    Control({{"v", 1}, {"t", "fin-ack"}});
                }
                else if (t == "fin-ack" && localFin)
                    finAck = true;
                else
                {
                    Fail();
                    return;
                }
            }
        }
        if (!ready || !local)
            return;
        const int grant = Window - creditGiven - int(local->bytesToWrite());
        if (!remoteFin && grant > 0)
        {
            Control({{"v", 1}, {"t", "credit"}, {"bytes", grant}});
            creditGiven += grant;
        }
        while (!localFin && local->bytesAvailable() && creditReceived && dc->bufferedAmount() < 128 * 1024)
        {
            const auto bytes = local->read(qMin(Chunk, creditReceived));
            if (bytes.isEmpty())
                break;
            dc->send(reinterpret_cast<const std::byte*>(bytes.constData()), bytes.size());
            if (report)
                report->Bytes(0, bytes.size());
            creditReceived -= int(bytes.size());
        }
        if (remoteFin && !writeClosed && !local->bytesToWrite())
        {
            writeClosed = true;
            const auto socket = local->socketDescriptor();
            if (socket != -1)
            {
#ifdef Q_OS_WIN
                ::shutdown(static_cast<SOCKET>(socket), SD_SEND);
#else
                ::shutdown(int(socket), SHUT_WR);
#endif
            }
        }
        if (local->state() == QAbstractSocket::UnconnectedState && !local->bytesAvailable() && !localFin)
        {
            localFin = true;
            Control({{"v", 1}, {"t", "fin"}});
            clock.restart();
        }
        if ((localFin && finAck && remoteFin && !dc->bufferedAmount())
            || ((localFin || remoteFin) && clock.elapsed() > 30000))
            Fail();
    }

    Api& api;
    QString path;
    QPointer<QTcpSocket> local;
    bool guest;
    quint16 port;
    bool defer;
    std::function<void(bool)> failed;
    std::function<void()> connected;
    std::function<bool()> choose;
    qint64 guestId;
    Report* report = nullptr;
    QTimer timer;
    QElapsedTimer clock;
    std::shared_ptr<Incoming> incoming = std::make_shared<Incoming>();
    std::unique_ptr<rtc::PeerConnection> pc;
    std::shared_ptr<rtc::DataChannel> dc;
    int sequence = 0, cursor = 0, creditGiven = 0, creditReceived = 0;
    QSet<QString> sent;
    bool sending = false, opened = false, committed = false, attached = false, ready = false;
    bool writeClosed = false;
    bool released = false, stopped = false, remoteFin = false, localFin = false, finAck = false;
};
}

void StartIce(QObject* scope, Api& api, const QString& id, const QJsonArray& stun, QTcpSocket* guest, quint16 port,
              bool defer, std::function<void(bool)> failed, std::function<void()> connected,
              std::function<bool()> choose, qint64 guestId)
{
    auto* ice = new Ice(scope, api, id, guest, port, defer, std::move(failed), std::move(connected), std::move(choose),
                        guestId);
    ice->Start(stun);
}
}
