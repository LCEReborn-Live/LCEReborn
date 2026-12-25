#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QPixmap>
#include <QString>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
class QWidget;

struct NetworkAccountRecord
{
    QString id;
    QString name;
    QString token;
    QString status;
    QString avatar;
};

class NetworkAccounts : public QObject
{
    Q_OBJECT

public:
    NetworkAccounts(const QString& url, const QString& path, QObject* parent = nullptr);

    const QMap<QString, NetworkAccountRecord>& Records() const { return mRecords; }
    const NetworkAccountRecord* Find(const QString& id) const;
    QString CurrentId() const;
    QString Url() const { return mUrl; }
    QString Path() const { return mPath; }

    bool Use(const QString& id);
    bool ReloadIfChanged();
    void SetLocked(bool locked) { mLocked = locked; }
    bool IsLocked() const { return mLocked; }

    void Refresh();
    void Link(QWidget* parent, std::function<void(QString)> linked, const QString& expectedId = QString());
    void SignOut(const QString& id);
    void Expire(const QString& token);

    QNetworkReply* Post(const QString& path, const QString& token, const QJsonObject& body = QJsonObject());
    void LoadAvatar(const QString& path, std::function<void(QPixmap)> loaded);

signals:
    void Changed();

private:
    void Read();
    bool Write();
    void Remove(const QString& id);
    void Verify(const QString& id, const QString& token);

    QString mUrl;
    QString mPath;
    QString mCurrentToken;
    QDateTime mModified;
    QMap<QString, NetworkAccountRecord> mRecords;
    QHash<QString, QPixmap> mAvatars;
    QNetworkAccessManager* mNetwork;
    bool mLocked = false;
};
