#pragma once

#include <QDir>
#include <QJsonObject>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <functional>

namespace PcNativeLive
{
using JsonCallback = std::function<void(int, const QJsonObject&)>;
class Api : public QObject
{
public:
    Api(const QUrl& origin, const QByteArray& token, QObject* parent);
    ~Api() override;
    void Call(QObject* scope, const QByteArray& method, const QString& path, const QJsonObject& body, JsonCallback done,
              int timeout = 8000);
    bool Loopback() const { return mOrigin.host() == "127.0.0.1"; }
    void SetDiagnostics(QDir directory) { mDiagnostics = directory.absolutePath(); }
    void Trace(const char* event, const char* route);
    void Trace(const char* event, const char* route, const QJsonObject& fields);
    using RawCallback = std::function<void(int, const QByteArray&, const QByteArray&)>;
    void Bytes(QObject* scope, const QByteArray& method, const QString& path, const QByteArray& payload,
               const QByteArray& contentType, RawCallback done, int timeout = 8000);

private:
    bool mClosing = false;
    QString mDiagnostics;
    QUrl mOrigin;
    QByteArray mToken;
    QNetworkAccessManager mNetwork;
};

QByteArray Read(const QDir& directory, const QString& name, int limit = 65536);
bool Write(const QDir& directory, const QString& name, const QByteArray& data);
QByteArray Line(const QJsonObject& obj);
}
