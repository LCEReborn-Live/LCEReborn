#pragma once
#include <QObject>
#include <QMap>
#include <QString>
#include <functional>
class QWidget;
class QNetworkAccessManager;
struct LiveAccountRecord
{
    QString id, name, token;
    QString status = "Sign in required";
    bool ready = false;
    bool persisted = false;
};
// Secrets never enter ProfileStore or the game's profile manifest.
class LiveAccounts : public QObject
{
    Q_OBJECT
public:
    explicit LiveAccounts(const QString& path, QObject* parent = nullptr);
    const QMap<QString, LiveAccountRecord>& Records() const { return mRecords; }
    const LiveAccountRecord* Find(const QString& id) const;
    void Restore(const QString& legacyToken = QString(), std::function<void(QString)> migrated = {});
    void Link(QWidget* parent, std::function<void(QString)> linked, const QString& expectedId = QString());
    void SignOut(const QString& id);
    void Expire(const QString& id);
    void Remove(const QString& id);
    static QString PlayerUuid(const QString& userId);
    static quint32 CosmeticSkinId(qint64 userId)
    {
        const quint32 id = static_cast<quint32>((static_cast<quint64>(userId) * 2654435761ULL) & 0x7fffffffULL);
        return 0x80000000u | (id == 0 ? 1u : id);
    }
signals:
    void Changed();
private:
    bool Save();
    void Verify(const QString& id, const QString& token, std::function<void(QString)> done = {});
    QString mPath;
    QMap<QString, LiveAccountRecord> mRecords;
    QNetworkAccessManager* mNetwork;
};
