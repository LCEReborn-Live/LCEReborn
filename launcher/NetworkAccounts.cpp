#include "NetworkAccounts.hpp"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QSaveFile>
#include <QTimer>
#include <QUrl>
#ifdef Q_OS_WIN
#include <windows.h>
#include <wincrypt.h>
#endif

namespace
{
const qint64 kMaxFileSize = 256 * 1024;
const int kPollInterval = 3000;

QByteArray Protect(QByteArray bytes, bool decrypt)
{
#ifdef Q_OS_WIN
    DATA_BLOB input{static_cast<DWORD>(bytes.size()), reinterpret_cast<BYTE*>(bytes.data())};
    DATA_BLOB output{};
    const bool ok = decrypt
        ? CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)
        : CryptProtectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output);
    if (!ok)
        return QByteArray();
    const QByteArray result(reinterpret_cast<const char*>(output.pbData), static_cast<qsizetype>(output.cbData));
    SecureZeroMemory(output.pbData, output.cbData);
    LocalFree(output.pbData);
    return result;
#else
    Q_UNUSED(bytes);
    Q_UNUSED(decrypt);
    return QByteArray();
#endif
}

int StatusOf(QNetworkReply* reply)
{
    return reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
}
}

NetworkAccounts::NetworkAccounts(const QString& url, const QString& path, QObject* parent)
    : QObject(parent), mUrl(url), mPath(path), mNetwork(new QNetworkAccessManager(this))
{
    Read();
}

const NetworkAccountRecord* NetworkAccounts::Find(const QString& id) const
{
    const auto found = mRecords.constFind(id);
    return found == mRecords.cend() ? nullptr : &found.value();
}

QString NetworkAccounts::CurrentId() const
{
    if (!mCurrentToken.isEmpty())
        for (const auto& record : mRecords)
            if (record.token == mCurrentToken)
                return record.id;
    return QString();
}

void NetworkAccounts::Read()
{
    const QMap<QString, NetworkAccountRecord> previous = mRecords;
    mRecords.clear();
    mCurrentToken.clear();
    mModified = QFileInfo(mPath).lastModified();

    QFile file(mPath);
    if (!file.open(QIODevice::ReadOnly) || file.size() > kMaxFileSize)
        return;
    const QJsonObject saved = QJsonDocument::fromJson(Protect(file.readAll(), true)).object();
    if (saved.value("url").toString() != mUrl)
        return;
    for (const QJsonValue& value : saved.value("accounts").toArray())
    {
        const QJsonObject entry = value.toObject();
        NetworkAccountRecord record;
        record.name = entry.value("onlineId").toString();
        record.token = entry.value("token").toString();
        record.id = entry.value("xuid").toString();
        if (record.id.isEmpty())
            record.id = record.name;
        if (record.name.isEmpty() || record.token.isEmpty())
            continue;
        record.status = "Signed in";
        const auto known = previous.constFind(record.id);
        if (known != previous.cend())
        {
            record.avatar = known->avatar;
            if (known->token == record.token)
                record.status = known->status;
        }
        mRecords.insert(record.id, record);
    }
    mCurrentToken = saved.value("token").toString();
}

bool NetworkAccounts::Write()
{
    if (mRecords.isEmpty())
    {
        const bool removed = !QFile::exists(mPath) || QFile::remove(mPath);
        mModified = QFileInfo(mPath).lastModified();
        return removed;
    }
    const QString current = CurrentId();
    QJsonArray accounts;
    for (const auto& record : mRecords)
    {
        const QJsonObject entry{{"token", record.token}, {"onlineId", record.name},
                                {"xuid", record.id == record.name ? QString() : record.id}};
        if (record.id == current)
            accounts.prepend(entry);
        else
            accounts.append(entry);
    }
    const auto* active = Find(current);
    const QJsonObject root{{"url", mUrl}, {"token", active ? active->token : QString()},
                           {"onlineId", active ? active->name : QString()}, {"accounts", accounts}};
    const QByteArray sealed = Protect(QJsonDocument(root).toJson(QJsonDocument::Compact), false);
    if (sealed.isEmpty() || !QDir().mkpath(QFileInfo(mPath).path()))
        return false;
    QSaveFile file(mPath);
    const bool saved = file.open(QIODevice::WriteOnly) && file.write(sealed) == sealed.size() && file.commit();
    mModified = QFileInfo(mPath).lastModified();
    return saved;
}

bool NetworkAccounts::ReloadIfChanged()
{
    if (QFileInfo(mPath).lastModified() == mModified)
        return false;
    Read();
    return true;
}

bool NetworkAccounts::Use(const QString& id)
{
    if (mLocked)
        return false;
    ReloadIfChanged();
    const auto* record = Find(id);
    if (!id.isEmpty() && record == nullptr)
        return false;
    const QString token = record ? record->token : QString();
    if (token == mCurrentToken)
        return true;
    mCurrentToken = token;
    return Write();
}

void NetworkAccounts::Remove(const QString& id)
{
    ReloadIfChanged();
    const auto* record = Find(id);
    if (record == nullptr)
        return;
    if (record->token == mCurrentToken)
        mCurrentToken.clear();
    mRecords.remove(id);
    Write();
    emit Changed();
}

void NetworkAccounts::Expire(const QString& token)
{
    if (mLocked || token.isEmpty())
        return;
    for (const auto& record : mRecords)
    {
        if (record.token == token)
        {
            Remove(QString(record.id));
            return;
        }
    }
}

void NetworkAccounts::SignOut(const QString& id)
{
    const auto* record = Find(id);
    if (mLocked || record == nullptr)
        return;
    QNetworkReply* reply = Post("logout", record->token);
    connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
    Remove(id);
}

QNetworkReply* NetworkAccounts::Post(const QString& path, const QString& token, const QJsonObject& body)
{
    QNetworkRequest request{QUrl(mUrl + "/api/game/" + path)};
    request.setTransferTimeout(10000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    if (!token.isEmpty())
        request.setRawHeader("Authorization", "Bearer " + token.toUtf8());
    return mNetwork->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
}

void NetworkAccounts::LoadAvatar(const QString& path, std::function<void(QPixmap)> loaded)
{
    if (!path.startsWith('/'))
        return;
    const auto cached = mAvatars.constFind(path);
    if (cached != mAvatars.cend())
    {
        loaded(cached.value());
        return;
    }
    QNetworkRequest request{QUrl(mUrl + path + "/64.png")};
    request.setTransferTimeout(8000);
    QNetworkReply* reply = mNetwork->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, path, loaded] {
        reply->deleteLater();
        QPixmap image;
        if (StatusOf(reply) != 200 || !image.loadFromData(reply->readAll()))
            return;
        mAvatars.insert(path, image);
        loaded(image);
    });
}

void NetworkAccounts::Verify(const QString& id, const QString& token)
{
    QNetworkReply* reply = Post("profile", token);
    connect(reply, &QNetworkReply::finished, this, [this, reply, id, token] {
        const int status = StatusOf(reply);
        const QJsonObject answer = QJsonDocument::fromJson(reply->readAll()).object();
        reply->deleteLater();
        const auto found = mRecords.find(id);
        if (found == mRecords.end() || found->token != token)
            return;
        if (status == 401)
        {
            Expire(token);
            return;
        }
        const QJsonObject me = answer.value("me").toObject();
        const QString name = me.value("onlineId").toString();
        if (status != 200 || name.isEmpty())
        {
            found->status = "Can't reach LCE Network";
            emit Changed();
            return;
        }
        const bool renamed = found->name != name;
        found->name = name;
        found->avatar = me.value("avatar").toString();
        found->status = me.value("banned").toBool() ? "Banned" : "Signed in";
        if (renamed && !mLocked)
            Write();
        emit Changed();
    });
}

void NetworkAccounts::Refresh()
{
    const QMap<QString, NetworkAccountRecord> records = mRecords;
    for (const auto& record : records)
        Verify(record.id, record.token);
}

void NetworkAccounts::Link(QWidget* parent, std::function<void(QString)> linked, const QString& expectedId)
{
    if (mLocked)
    {
        QMessageBox::information(parent, "LCE Network", "Close the game before changing accounts here.");
        return;
    }
    auto* notice = new QMessageBox(QMessageBox::Information, "LCE Network", "Starting browser sign-in...",
                                   QMessageBox::Cancel, parent);
    notice->setAttribute(Qt::WA_DeleteOnClose);
    QPointer<QMessageBox> safe(notice);
    QNetworkReply* start = Post("link/start", QString(), QJsonObject{{"deviceName", "LCEReborn Launcher"}});
    connect(start, &QNetworkReply::finished, this, [this, start, safe, linked, expectedId] {
        const int status = StatusOf(start);
        const QJsonObject data = QJsonDocument::fromJson(start->readAll()).object();
        start->deleteLater();
        if (!safe)
            return;
        const QJsonObject poll{{"linkId", data.value("linkId")}, {"pollSecret", data.value("pollSecret")}};
        const QString code = data.value("code").toString();
        const QUrl url(data.value("verifyUrl").toString());
        if (status != 201 || code.isEmpty() || (url.scheme() != "https" && url.scheme() != "http"))
        {
            safe->setText("LCE Network can't be reached. Check your connection and try again.");
            return;
        }
        if (!QDesktopServices::openUrl(url))
        {
            safe->setText("Your browser could not be opened.");
            return;
        }
        safe->setText("Approve the sign-in in your browser. Your code is " + code + ".");
        auto* timer = new QTimer(safe);
        timer->setInterval(kPollInterval);
        connect(timer, &QTimer::timeout, this, [this, safe, timer, poll, linked, expectedId] {
            if (!safe || timer->property("waiting").toBool())
                return;
            timer->setProperty("waiting", true);
            QNetworkReply* reply = Post("link/poll", QString(), poll);
            QPointer<QTimer> safeTimer(timer);
            connect(reply, &QNetworkReply::finished, this, [this, reply, safe, safeTimer, linked, expectedId] {
                const int status = StatusOf(reply);
                const QJsonObject answer = QJsonDocument::fromJson(reply->readAll()).object();
                reply->deleteLater();
                if (!safe || !safeTimer)
                    return;
                safeTimer->setProperty("waiting", false);
                const QString state = answer.value("status").toString();
                if (status == 0 || status == 429 || status >= 500 || state == "pending")
                    return;
                safeTimer->stop();
                const QJsonObject me = answer.value("me").toObject();
                const QString id = me.value("xuid").toString();
                const QString name = me.value("onlineId").toString();
                const QString token = answer.value("token").toString();
                if (state != "approved" || id.isEmpty() || name.isEmpty() || token.isEmpty())
                {
                    safe->setText("The sign-in was not approved, or it expired. Try again.");
                    return;
                }
                if (!expectedId.isEmpty() && expectedId != id)
                {
                    QNetworkReply* logout = Post("logout", token);
                    connect(logout, &QNetworkReply::finished, logout, &QObject::deleteLater);
                    safe->setText("That is a different account. Sign in with the account linked to this profile.");
                    return;
                }
                if (mLocked)
                {
                    safe->setText("Close the game before changing accounts here.");
                    return;
                }
                ReloadIfChanged();
                const bool current = CurrentId() == id;
                mRecords[id] = {id, name, token, me.value("banned").toBool() ? "Banned" : "Signed in",
                                me.value("avatar").toString()};
                if (current)
                    mCurrentToken = token;
                if (!Write())
                {
                    mRecords.remove(id);
                    safe->setText("The sign-in could not be saved on this computer.");
                    emit Changed();
                    return;
                }
                emit Changed();
                linked(id);
                safe->close();
            });
        });
        timer->start();
    });
    notice->show();
}
