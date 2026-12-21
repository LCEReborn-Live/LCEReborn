#include "PcNativeLive.hpp"
#include "LiveProfile.hpp"
#include "LiveCosmeticPack.hpp"
#include <QSemaphore>
#include <QEventLoop>
#include <QPointer>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QThread>
#include <QTimer>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <cerrno>
#include <poll.h>
#include <unistd.h>
#endif

namespace PcNativeLive
{
AccountState VerifyAccountResponse(int status, bool complete, const QByteArray& body, const QString& id,
                                   const QString& username)
{
    if (status == 401 || status == 403)
        return AccountState::Expired;
    if (status != 200 || !complete)
        return AccountState::Unavailable;

    const auto user = QJsonDocument::fromJson(body).object();
    const auto userId = user.value("id");
    const qint64 numericId = userId.toInteger();
    const QString actualId = userId.isString() ? userId.toString()
                             : numericId > 0   ? QString::number(numericId)
                                               : QString();
    const QString actualName = user.value("username").toString();
    if (actualId.isEmpty() || actualName.isEmpty())
        return AccountState::Unavailable;
    return actualId == id && actualName == username ? AccountState::Ready : AccountState::Expired;
}

namespace
{
constexpr int MaxMessage = 128 * 1024;
constexpr int MaxAccountResponse = 64 * 1024;

QByteArray ReadSession()
{
    QByteArray data;
    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < 5000 && data.size() < MaxMessage)
    {
        char chunk[4096];
        const int capacity = qMin<int>(sizeof(chunk), MaxMessage - data.size());
#ifdef Q_OS_WIN
        const HANDLE pipe = GetStdHandle(STD_INPUT_HANDLE);
        DWORD available = 0;
        if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr))
            return {};
        if (available == 0)
        {
            QThread::msleep(5);
            continue;
        }
        DWORD count = 0;
        if (!ReadFile(pipe, chunk, qMin<DWORD>(available, capacity), &count, nullptr) || count == 0)
            return {};
#else
        pollfd pipe{STDIN_FILENO, POLLIN, 0};
        const int ready = poll(&pipe, 1, 5000 - static_cast<int>(clock.elapsed()));
        if (ready < 0 && errno == EINTR)
            continue;
        if (ready <= 0 || !(pipe.revents & POLLIN))
            return {};
        const auto count = read(STDIN_FILENO, chunk, capacity);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            return {};
#endif
        data.append(chunk, count);
        const qsizetype newline = data.indexOf('\n');
        if (newline >= 0)
            return newline == data.size() - 1 ? data.left(newline) : QByteArray();
    }
    return {};
}

struct Account
{
    QString id;
    QString uuid;
    QString name;
    QByteArray token;
    bool owner;
    bool revoked = false;
    bool initialCheckComplete = false;
    Api* api = nullptr;
    Worlds* worlds = nullptr;
};

bool ParseSession(const QByteArray& message, QList<Account>& accounts)
{
    const auto init = QJsonDocument::fromJson(message).object();
    const auto entries = init.value("accounts").toArray();
    if (entries.isEmpty() || entries.size() > 64 || init.value("version").toInt() != 1)
        return false;
    const QRegularExpression idPattern("^[1-9][0-9]{0,15}\\z");
    const QRegularExpression uuidPattern("^[a-f0-9]{32}\\z");
    const QRegularExpression tokenPattern("^[a-f0-9]{64}\\z");
    QSet<QString> ids, uuids;
    bool owner = false;
    for (const auto& entry : entries)
    {
        const auto object = entry.toObject();
        Account account{object.value("id").toString(), object.value("uuid").toString(),
                        object.value("username").toString(), object.value("token").toString().toLatin1(),
                        object.value("owner").toBool()};
        if (!idPattern.match(account.id).hasMatch() || !uuidPattern.match(account.uuid).hasMatch()
            || !tokenPattern.match(QString::fromLatin1(account.token)).hasMatch() || account.name.isEmpty()
            || account.name.size() > 64 || ids.contains(account.id) || uuids.contains(account.uuid)
            || (owner && account.owner))
            return false;
        ids.insert(account.id);
        uuids.insert(account.uuid);
        owner |= account.owner;
        accounts.append(std::move(account));
    }
    return true;
}

class Worker : public QObject
{
public:
    Worker(QDir directory, QList<Account> accounts, QString route, QString packs, QUrl origin, bool diagnostics)
        : mDirectory(std::move(directory)),
          mAccounts(std::move(accounts)),
          route(std::move(route)),
          packs(std::move(packs)),
          origin(std::move(origin)),
          diagnostics(diagnostics)
    {
    }

    QSemaphore verified;
    bool ownerReady = true;

    void Shutdown()
    {
        for (auto& account : mAccounts)
        {
            if (!account.worlds || account.revoked)
                continue;
            QEventLoop drain;
            bool complete = false;
            QPointer<QEventLoop> guard(&drain);
            account.worlds->Close([guard, &complete] {
                if (guard)
                {
                    complete = true;
                    guard->quit();
                }
            });
            if (!complete)
            {
                QTimer::singleShot(3500, &drain, &QEventLoop::quit);
                drain.exec();
            }
        }
    }

    ~Worker() override
    {
        if (!mNetwork)
            return;
        for (auto* reply : mNetwork->findChildren<QNetworkReply*>())
            reply->disconnect(this);
        delete mNetwork;
    }

    void Start()
    {
        mNetwork = new QNetworkAccessManager(this);
        auto* timer = new QTimer(this);
        connect(timer, &QTimer::timeout, this, [this] {
            CheckRevocations();
            if (++mTicks % 60 == 0)
                VerifyAccounts();
        });
        timer->start(1000);
        pending = mAccounts.size();
        CheckRevocations();
        VerifyAccounts();
    }

private:
    void Checked(Account& account, bool ready)
    {
        if (account.initialCheckComplete)
            return;
        account.initialCheckComplete = true;
        if (account.owner && !ready)
            ownerReady = false;
        if (--pending == 0)
            verified.release();
    }

    void Cosmetics(Account* account)
    {
        if (packs.isEmpty())
        {
            Checked(*account, true);
            return;
        }
        struct Assets
        {
            int pending = 2;
            QByteArray skin, cape;
            bool available = true;
        };
        auto assets = std::make_shared<Assets>();
        for (const QString& kind : {QString("skin"), QString("cape")})
        {
            account->api->Bytes(
                this, "GET", "/users/" + account->id + "/" + kind, {}, {},
                [this, account, kind, assets](int status, const QByteArray& bytes, const QByteArray& type) {
                    if (status == 200 && type.startsWith("image/png") && bytes.size() <= 512 * 1024)
                    {
                        (kind == "skin" ? assets->skin : assets->cape) = bytes;
                        Write(QDir(mDirectory.filePath("accounts/" + account->uuid)), kind + ".png", bytes);
                    }
                    else if (status != 404)
                        assets->available = false;
                    if (--assets->pending)
                        return;
                    if (!account->revoked && assets->available)
                    {
                        QDir dir(packs);
                        const auto name = "LCE-Live-Cosmetics-" + account->id + ".pck";
                        const auto pack = BuildLiveCosmeticPck(account->id.toLongLong(), account->name, assets->skin,
                                                               assets->cape);
                        if (!pack.isEmpty() && dir.mkpath("."))
                            Write(dir, name, pack);
                        else if (assets->skin.isEmpty() && assets->cape.isEmpty())
                            dir.remove(name);
                    }
                    Checked(*account, !account->revoked);
                },
                5000);
        }
    }

    void WriteState(const Account& account, const QByteArray& state)
    {
        const QString directory = "accounts/" + account.uuid;
        if (!mDirectory.mkpath(directory))
            return;
        QSaveFile file(mDirectory.filePath(directory + "/auth.state"));
        if (file.open(QIODevice::WriteOnly) && file.write(state) == state.size())
            file.commit();
    }

    void CheckRevocations()
    {
        QFile source(mDirectory.filePath("revoked-accounts.txt"));
        if (!source.open(QIODevice::ReadOnly))
            return;
        const auto revoked = source.read(2048).split('\n');
        for (auto& account : mAccounts)
        {
            if (!account.revoked && revoked.contains(account.id.toLatin1()))
            {
                account.revoked = true;
                delete account.api;
                account.api = nullptr;
                account.token.clear();
                WriteState(account, "expired");
                Checked(account, false);
            }
        }
    }

    void VerifyAccounts()
    {
        for (auto& account : mAccounts)
        {
            if (account.revoked)
                continue;
            QNetworkRequest request(origin.resolved(QUrl("/v1/me")));
            request.setTransferTimeout(10000);
            request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
            request.setRawHeader("Authorization", "Bearer " + account.token);
            auto* reply = mNetwork->get(request);
            reply->setReadBufferSize(MaxAccountResponse + 1);
            QTimer::singleShot(10000, reply, &QNetworkReply::abort);
            connect(reply, &QIODevice::readyRead, this, [reply] {
                if (reply->bytesAvailable() > MaxAccountResponse)
                    reply->abort();
            });
            auto* identity = &account;
            connect(reply, &QNetworkReply::finished, this, [this, reply, identity] {
                reply->deleteLater();
                CheckRevocations();
                if (identity->revoked)
                {
                    Checked(*identity, false);
                    return;
                }
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const bool complete = reply->error() == QNetworkReply::NoError
                                      && reply->bytesAvailable() <= MaxAccountResponse;
                switch (VerifyAccountResponse(status, complete, reply->readAll(), identity->id, identity->name))
                {
                case AccountState::Ready:
                    if (!identity->api)
                    {
                        identity->api = new Api(origin, identity->token, this);
                        if (diagnostics && identity->owner)
                            identity->api->SetDiagnostics(mDirectory);
                        identity->worlds = identity->owner ? new Worlds(*identity->api, mDirectory, identity->name,
                                                                        route, identity->api)
                                                           : nullptr;
                        new LiveProfile(*identity->api, mDirectory, identity->uuid, identity->worlds, identity->api);
                        Cosmetics(identity);
                    }
                    WriteState(*identity, "ready");
                    break;
                case AccountState::Expired:
                    identity->revoked = true;
                    delete identity->api;
                    identity->api = nullptr;
                    identity->token.clear();
                    WriteState(*identity, "expired");
                    Checked(*identity, false);
                    break;
                case AccountState::Unavailable:
                    WriteState(*identity, "unavailable");
                    Checked(*identity, false);
                    break;
                }
            });
        }
    }

    QDir mDirectory;
    QList<Account> mAccounts;
    QNetworkAccessManager* mNetwork = nullptr;
    unsigned mTicks = 0;
    int pending = 0;
    QString route, packs;
    QUrl origin;
    bool diagnostics;
};
}

struct Session::Impl
{
    explicit Impl(const char* executable)
        : executableName(executable),
          arguments{executableName.data(), nullptr},
          app(argc, arguments)
    {
    }
    QByteArray executableName;
    int argc = 1;
    char* arguments[2];
    QCoreApplication app;
    QThread thread;
    Worker* worker = nullptr;
};

Session::Session() = default;
Session::~Session()
{
    Stop();
}

bool Session::Start(const char* executable)
{
    if (qEnvironmentVariableIntValue("LCE_NATIVE_LIVE_SESSION") != 1)
        return true;

    if (mImpl)
        return false;
    const QString directory = qEnvironmentVariable("LCE_LIVE_DIR");
    QList<Account> accounts;
    const auto payload = ReadSession();
    const auto init = QJsonDocument::fromJson(payload).object();
    QUrl origin("https://api.lcereborn.xyz");
    // Only the launcher-owned pipe can select a loopback API for local sessions.
    const int localPort = init.value("localApiPort").toInt();
    if (localPort > 0 && localPort <= 65535)
        origin = QUrl(QString("http://127.0.0.1:%1").arg(localPort));
    if (directory.isEmpty() || !QDir::isAbsolutePath(directory) || !QDir(directory).exists()
        || !ParseSession(payload, accounts))
        return false;

    mImpl = std::make_unique<Impl>(executable);
    auto* worker = new Worker(QDir(directory), std::move(accounts), init.value("route").toString(),
                              init.value("packs").toString(), origin, init.value("diagnostics").toBool());
    mImpl->worker = worker;
    worker->moveToThread(&mImpl->thread);
    QObject::connect(&mImpl->thread, &QThread::started, worker, &Worker::Start);
    QObject::connect(&mImpl->thread, &QThread::finished, worker, &QObject::deleteLater);
    mImpl->thread.start();
    return worker->verified.tryAcquire(1, 18000) && worker->ownerReady;
}

void Session::Stop()
{
    if (!mImpl)
        return;
    if (mImpl->thread.isRunning())
        QMetaObject::invokeMethod(mImpl->worker, &Worker::Shutdown, Qt::BlockingQueuedConnection);
    mImpl->thread.quit();
    mImpl->thread.wait();
    mImpl.reset();
}
}
