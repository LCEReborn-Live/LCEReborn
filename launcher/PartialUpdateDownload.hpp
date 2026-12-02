#ifndef LAUNCHER_PARTIALUPDATEDOWNLOAD_HPP
#define LAUNCHER_PARTIALUPDATEDOWNLOAD_HPP

#include "PartialUpdate.hpp"
#include <QUrl>
#include <functional>

class QIODevice;

namespace PartialUpdate
{
struct Offer
{
    QString version;
    QUrl packageUrl;
    QByteArray packageHash, baseId, targetId;
    qint64 bytes = 0;
    Plan plan;
};

Offer FindOffer(const QString& root, const QUrl& releasePage);
Offer FindOffer(const QString& root, const QUrl& releasePage,
                const std::function<QByteArray(const QUrl&, qint64, const QByteArray&)>& read);
QString DownloadPackage(const Offer& offer);
bool IsOfficialReleasePage(const QUrl& url);
void TransferVerified(const QUrl& url, QIODevice& destination, qint64 limit, const QByteArray& expected,
                      const std::function<bool(const QUrl&)>& allowed);
}

#endif
