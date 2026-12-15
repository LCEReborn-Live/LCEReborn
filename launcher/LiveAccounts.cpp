#include "LiveAccounts.hpp"
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QSettings>
#include <QTimer>
#include <QUrl>
#ifdef Q_OS_MACOS
#include "MacKeychain.hpp"
#include <QUuid>
#endif
#ifdef Q_OS_LINUX
#include <QProcess>
#include <QUuid>
#endif
#ifdef Q_OS_WIN
#include <windows.h>
#include <wincrypt.h>
#endif

namespace {
#ifdef Q_OS_MACOS
bool Keyring(const QString& operation, const QString& key, QByteArray& token)
{
    return MacKeychain(operation, key, token);
}
#elif defined(Q_OS_LINUX)
bool Keyring(const QString& operation, const QString& key, QByteArray& token)
{
    QProcess tool;
    QStringList args{operation};
    if (operation == "store") args << "--label=LCEReborn Live";
    args << "application" << "LCEReborn" << "session" << key;
    tool.start("secret-tool", args);
    if (!tool.waitForStarted(2000)) return false;
    if (operation == "store") tool.write(token);
    tool.closeWriteChannel();
    if (!tool.waitForFinished(5000)) {
        tool.kill();
        tool.waitForFinished();
        return false;
    }
    if (tool.exitStatus() != QProcess::NormalExit || tool.exitCode() != 0) return false;
    if (operation == "lookup") token = tool.readAllStandardOutput().trimmed();
    return true;
}
#else
QByteArray Protect(QByteArray bytes, bool decrypt)
{
#ifdef Q_OS_WIN
    DATA_BLOB in{static_cast<DWORD>(bytes.size()), reinterpret_cast<BYTE*>(bytes.data())}, out{};
    const bool ok = decrypt
        ? CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)
        : CryptProtectData(&in, L"LCE Live account", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out);
    if (!ok) return {};
    QByteArray result(reinterpret_cast<char*>(out.pbData), int(out.cbData));
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return result;
#else
    Q_UNUSED(bytes); Q_UNUSED(decrypt);
    return {}; // Explicitly session-only on platforms without a secure store.
#endif
}
#endif
QNetworkRequest Request(const QString& path, const QString& token = {})
{
    QNetworkRequest request{QUrl("https://api.lcereborn.xyz/v1/" + path)};
    request.setTransferTimeout(10000);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    if (!token.isEmpty()) request.setRawHeader("Authorization", "Bearer " + token.toUtf8());
    return request;
}
}
LiveAccounts::LiveAccounts(const QString& path, QObject* parent)
    : QObject(parent), mPath(path), mNetwork(new QNetworkAccessManager(this))
{
    QSettings settings(mPath, QSettings::IniFormat);
    for (const QString& id : settings.childGroups()) {
        bool ok = false;
        if (id.toLongLong(&ok) <= 0 || !ok) continue;
        LiveAccountRecord record;
        record.id = id;
        record.name = settings.value(id + "/name").toString();
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
        const QString key = settings.value(id + "/keyring").toString();
        QByteArray token;
        if (!key.isEmpty() && Keyring("lookup", key, token))
            record.token = QString::fromUtf8(token);
#else
        record.token = QString::fromUtf8(Protect(QByteArray::fromBase64(settings.value(id + "/session").toByteArray()), true));
#endif
        record.persisted = !record.token.isEmpty();
        mRecords.insert(id, record);
    }
}
const LiveAccountRecord* LiveAccounts::Find(const QString& id) const
{
    auto it = mRecords.constFind(id);
    return it == mRecords.cend() ? nullptr : &it.value();
}
QString LiveAccounts::PlayerUuid(const QString& id)
{
    return QString::fromLatin1(QCryptographicHash::hash("LCEReborn-Live-player-v1:" + id.toUtf8(),
                                                      QCryptographicHash::Sha256).left(16).toHex());
}
bool LiveAccounts::Save()
{
    QSettings settings(mPath, QSettings::IniFormat);
    for (auto& record : mRecords) {
        settings.setValue(record.id + "/name", record.name);
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
        if (record.token.isEmpty() || record.persisted) continue;
        const QString field = record.id + "/keyring";
        const QString key = settings.value(field, QUuid::createUuid().toString(QUuid::WithoutBraces)).toString();
        QByteArray token = record.token.toUtf8();
        record.persisted = Keyring("store", key, token);
        if (record.persisted) settings.setValue(field, key);
#else
        const QByteArray encrypted = record.token.isEmpty() ? QByteArray() : Protect(record.token.toUtf8(), false);
        record.persisted = !encrypted.isEmpty();
        if (record.persisted) settings.setValue(record.id + "/session", encrypted.toBase64());
        else settings.remove(record.id + "/session");
#endif
    }
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        for (auto& record : mRecords) record.persisted = false;
        return false;
    }
    return true;
}
void LiveAccounts::Verify(const QString& id, const QString& token, std::function<void(QString)> done)
{
    auto* reply = mNetwork->get(Request("me", token));
    connect(reply, &QNetworkReply::finished, this, [this, reply, id, token, done] {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto user = QJsonDocument::fromJson(reply->readAll()).object();
        reply->deleteLater();
        // A sign-out/removal or a more recent sign-in wins over this reply.
        if (!id.isEmpty() && (!Find(id) || Find(id)->token != token)) return;
        const QString verifiedId = QString::number(user.value("id").toVariant().toLongLong());
        const QString name = user.value("username").toString();
        if (status == 200 && verifiedId.toLongLong() > 0 && !name.isEmpty() && (id.isEmpty() || verifiedId == id)) {
            const auto* previous = Find(verifiedId);
            const bool persisted = previous && previous->token == token && previous->persisted;
            mRecords[verifiedId] = {verifiedId, name, token, "Signed in", true, persisted};
            Save();
            emit Changed();
            if (done) done(verifiedId);
        } else if (!id.isEmpty()) {
            auto& account = mRecords[id];
            account.ready = false;
            account.status = status == 401 || status == 403 ? "Sign in required" : "Cannot verify session; check connection";
            if (status == 401 || status == 403) { Expire(id); return; }
            emit Changed();
        }
    });
}
void LiveAccounts::Restore(const QString& legacy, std::function<void(QString)> migrated)
{
    for (const auto& record : mRecords) if (!record.token.isEmpty()) Verify(record.id, record.token);
    if (!legacy.isEmpty()) Verify({}, legacy, migrated);
}
void LiveAccounts::Link(QWidget* parent, std::function<void(QString)> linked, const QString& expectedId)
{
    auto* notice = new QMessageBox(QMessageBox::Information, "LCE Live",
        "Starting browser sign-in...", QMessageBox::Cancel, parent);
    notice->setAttribute(Qt::WA_DeleteOnClose);
    QPointer<QMessageBox> safe(notice);
    auto* start = mNetwork->post(Request("device/start"), "{}");
    connect(start, &QNetworkReply::finished, this, [this, start, safe, linked, expectedId] {
        const auto data = QJsonDocument::fromJson(start->readAll()).object();
        const QString code = data.value("device_code").toString(), userCode = data.value("user_code").toString();
        const bool ok = start->error() == QNetworkReply::NoError && code.size() == 64 && userCode.size() == 12;
        start->deleteLater();
        if (!safe) return;
        if (!ok) { safe->setText("Could not start sign-in. Check your connection."); return; }
        QUrl url("https://lcereborn.xyz/authorize?v=2"); url.setFragment(userCode);
        if (!QDesktopServices::openUrl(url)) { safe->setText("Could not open the browser."); return; }
        safe->setText("Confirm sign-in in your browser. Verify this code: " + userCode);
        auto* timer = new QTimer(safe); timer->setInterval(3000);
        connect(timer, &QTimer::timeout, this, [this, safe, timer, code, linked, expectedId] {
            if (!safe || timer->property("waiting").toBool()) return;
            timer->setProperty("waiting", true);
            auto* reply = mNetwork->post(Request("device/token"),
                QJsonDocument(QJsonObject{{"device_code", code}}).toJson(QJsonDocument::Compact));
            QPointer<QTimer> safeTimer(timer);
            connect(reply, &QNetworkReply::finished, this, [this, reply, safe, safeTimer, linked, expectedId] {
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const auto answer = QJsonDocument::fromJson(reply->readAll()).object();
                reply->deleteLater();
                if (!safe || !safeTimer) return;
                safeTimer->setProperty("waiting", false);
                if (status == 202) return;
                safeTimer->stop();
                const auto user = answer.value("user").toObject();
                const QString id = QString::number(user.value("id").toVariant().toLongLong());
                const QString name = user.value("username").toString(), token = answer.value("token").toString();
                if (status != 201 || id.toLongLong() <= 0 || name.isEmpty() || token.isEmpty()) {
                    safe->setText("Sign-in was declined, expired, or could not be completed."); return;
                }
                if (!expectedId.isEmpty() && expectedId != id) {
                    safe->setText("This is a different account. Sign in with the linked account."); return;
                }
                mRecords[id] = {id, name, token, "Signed in", true, false};
                Save(); emit Changed();
                linked(id);
                safe->close();
            });
        });
        timer->start();
    });
    notice->show();
}
void LiveAccounts::SignOut(const QString& id)
{
    if (!Find(id)) return;
    const QString token = mRecords[id].token;
    Expire(id);
    if (!token.isEmpty()) {
        auto* reply = mNetwork->deleteResource(Request("sessions/current", token));
        connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
    }
}
void LiveAccounts::Expire(const QString& id)
{
    if (!Find(id)) return;
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    QSettings settings(mPath, QSettings::IniFormat);
    const QString field = id + "/keyring";
    const QString key = settings.value(field).toString();
    settings.remove(field);
    QByteArray unused;
    if (!key.isEmpty()) Keyring("clear", key, unused);
#endif
    mRecords[id].persisted = false;
    mRecords[id].token.clear(); mRecords[id].ready = false; mRecords[id].status = "Sign in required";
    Save(); emit Changed();
}
void LiveAccounts::Remove(const QString& id)
{
    SignOut(id);
    mRecords.remove(id);
    QSettings(mPath, QSettings::IniFormat).remove(id);
    emit Changed();
}
