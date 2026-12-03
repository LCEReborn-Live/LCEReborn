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
                      const std::function<bool(const QUrl&)>& allowed, qint64 offset = 0, qint64 total = 0);

#ifdef Q_OS_LINUX
struct ImageOffer
{
    QString version, path;
    QUrl url;
    QByteArray sourceHash, targetHash;
    qint64 size = 0;
    qint64 bytes = 0;
    QList<qint64> localOffsets;
};

ImageOffer FindImageOffer(const QString& path, const QUrl& releasePage);
ImageOffer PlanImage(const QString& path, const QByteArray& manifest, const QString& tag, const QUrl& url,
                     qint64 size, const QByteArray& digest);
void ApplyImage(const ImageOffer& offer);
void ApplyImage(const ImageOffer& offer, const std::function<void(QIODevice&, qint64, qint64)>& download);
#endif
}

#endif
