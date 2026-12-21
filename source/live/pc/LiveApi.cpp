#include "LiveApi.hpp"

#include <QFile>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QSaveFile>
#include <QTimer>

namespace PcNativeLive
{
Api::Api(const QUrl& origin, const QByteArray& token, QObject* parent) : QObject(parent), mOrigin(origin), mToken(token)
{
}

Api::~Api()
{
    mClosing = true;
    // Service destructors may retire an in-flight negotiation.
    while (!children().isEmpty())
        delete children().front();
}

void Api::Trace(const char* event, const char* route)
{
    Trace(event, route, {});
}

void Api::Trace(const char* event, const char* route, const QJsonObject& fields)
{
    if (mDiagnostics.isEmpty())
        return;
    QFile file(QDir(mDiagnostics).filePath("network-diagnostics.jsonl"));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append))
        return;
    if (file.size() > 256 * 1024)
        file.resize(0);
    auto record = fields;
    record.insert("event", event);
    record.insert("route", route);
    file.write(Line(record));
}

void Api::Call(QObject* scope, const QByteArray& method, const QString& path, const QJsonObject& body,
               JsonCallback done, int timeout)
{
    Bytes(
        scope, method, path, body.isEmpty() ? QByteArray() : QJsonDocument(body).toJson(QJsonDocument::Compact),
        body.isEmpty() ? QByteArray() : QByteArray("application/json"),
        [done = std::move(done)](int status, const QByteArray& bytes, const QByteArray&) {
            if (done)
                done(status, QJsonDocument::fromJson(bytes).object());
        },
        timeout);
}

void Api::Bytes(QObject* scope, const QByteArray& method, const QString& path, const QByteArray& payload,
                const QByteArray& contentType, RawCallback done, int timeout)
{
    if (mClosing)
        return;
    QUrl url = mOrigin;
    const int query = path.indexOf('?');
    url.setPath("/v1" + path.left(query));
    if (query >= 0)
        url.setQuery(path.mid(query + 1));
    QNetworkRequest request(url);
    request.setRawHeader("Authorization", "Bearer " + mToken);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    if (!contentType.isEmpty())
        request.setRawHeader("Content-Type", contentType);
    auto* reply = mNetwork.sendCustomRequest(request, method, payload);
    constexpr int limit = 1024 * 1024;
    reply->setReadBufferSize(limit + 1);
    connect(reply, &QNetworkReply::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > limit)
            reply->abort();
    });
    connect(scope, &QObject::destroyed, reply, [reply] {
        reply->deleteLater();
    });
    connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
    QTimer::singleShot(timeout, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::finished, scope, [reply, done = std::move(done)] {
        int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError && status < 400)
            status = 0;
        if (done)
            done(status, reply->readAll(), reply->rawHeader("Content-Type"));
    });
}

QByteArray Read(const QDir& directory, const QString& name, int limit)
{
    QFile file(directory.filePath(name));
    if (!file.open(QIODevice::ReadOnly) || file.size() > limit)
        return {};
    const auto data = file.read(limit + 1);
    return data.size() <= limit ? data : QByteArray();
}

bool Write(const QDir& directory, const QString& name, const QByteArray& data)
{
    QSaveFile file(directory.filePath(name));
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}

QByteArray Line(const QJsonObject& obj)
{
    return QJsonDocument(obj).toJson(QJsonDocument::Compact) + '\n';
}
}
