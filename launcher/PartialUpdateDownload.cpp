#include "PartialUpdateDownload.hpp"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStorageInfo>
#include <QTemporaryFile>
#include <QTimer>

#include <stdexcept>

namespace PartialUpdate
{
namespace
{
const QString Repo = "LCEReborn-Live/LCEReborn";
const QString Prefix = '/' + Repo + "/releases/tag/";

[[noreturn]] void Fail(const QString& text)
{
    throw std::runtime_error(text.toStdString());
}

bool ValidHost(const QUrl& url)
{
    const QString host = url.host();
    return url.isValid() && url.scheme() == "https" && url.port(443) == 443 && url.userInfo().isEmpty()
           && (host == "github.com" || host == "api.github.com" || host == "release-assets.githubusercontent.com"
               || host == "objects.githubusercontent.com");
}

}

void TransferVerified(const QUrl& url, QIODevice& destination, qint64 limit, const QByteArray& expected,
                      const std::function<bool(const QUrl&)>& allowed)
{
    if (!allowed(url) || limit <= 0)
        Fail("The release contains an invalid download URL or size.");
    QNetworkAccessManager network;
    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", "LCEReborn-Launcher");
    request.setRawHeader("Accept", url.host() == "api.github.com" ? "application/vnd.github+json"
                                                               : "application/octet-stream");
    request.setTransferTimeout(30000);
    request.setMaximumRedirectsAllowed(4);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
    QNetworkReply* reply = network.get(request);
    reply->setReadBufferSize(1024 * 1024);
    QEventLoop loop;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 received = 0;
    bool saved = true;
    const auto drain = [&] {
        const QByteArray bytes = reply->readAll();
        if (!saved || bytes.isEmpty())
            return;
        if (bytes.size() > limit - received || destination.write(bytes) != bytes.size())
        {
            saved = false;
            reply->abort();
            return;
        }
        hash.addData(bytes);
        received += bytes.size();
    };
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, drain);
    QObject::connect(reply, &QNetworkReply::redirected, &loop, [reply, &allowed](const QUrl& redirect) {
        if (allowed(reply->url().resolved(redirect)))
            reply->redirectAllowed();
        else
            reply->abort();
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer::singleShot(10 * 60 * 1000, reply, &QNetworkReply::abort);
    if (!reply->isFinished())
        loop.exec();
    drain();
    if (!saved || reply->error() != QNetworkReply::NoError)
        Fail("Download interrupted or could not be saved: " + reply->errorString());
    if (!expected.isEmpty() && (received != limit || hash.result().toHex() != expected))
        Fail("The downloaded file does not match its published size and SHA-256.");
}

namespace
{
QByteArray Read(const QUrl& url, qint64 limit, const QByteArray& expected)
{
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    TransferVerified(url, buffer, limit, expected, ValidHost);
    return buffer.data();
}

QJsonObject Object(const QByteArray& raw)
{
    const auto doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
        Fail("GitHub provided invalid update metadata.");
    return doc.object();
}

struct Asset
{
    QUrl url;
    qint64 bytes = 0;
    QByteArray digest;
};

Asset FindAsset(const QJsonArray& assets, const QString& tag, const QString& name)
{
    for (const auto& value : assets)
    {
        const auto asset = value.toObject();
        if (asset.value("name") != name)
            continue;
        const QUrl url(asset.value("browser_download_url").toString());
        const QByteArray digest = asset.value("digest").toString().toLatin1();
        const qint64 size = asset.value("size").toInteger(-1);
        const QString path = '/' + Repo + "/releases/download/" + tag + '/' + name;
        if (ValidHost(url) && url.host() == "github.com" && url.path() == path && !url.hasQuery()
            && !url.hasFragment() && size > 0 && digest.startsWith("sha256:") && ValidHash(digest.mid(7)))
            return {url, size, digest.mid(7)};
        Fail("The release is missing verified metadata for " + name + '.');
    }
    Fail("This release does not provide " + name + '.');
}
}

bool IsOfficialReleasePage(const QUrl& url)
{
    return ValidHost(url) && url.host() == "github.com" && url.path().startsWith(Prefix)
           && url.path().size() > Prefix.size() && !url.hasQuery() && !url.hasFragment();
}

Offer FindOffer(const QString& root, const QUrl& releasePage)
{
    return FindOffer(root, releasePage, Read);
}

Offer FindOffer(const QString& root, const QUrl& releasePage,
                const std::function<QByteArray(const QUrl&, qint64, const QByteArray&)>& read)
{
    if (!IsOfficialReleasePage(releasePage))
        Fail("The update must come from the official GitHub release.");
    const QString tag = releasePage.path().mid(Prefix.size());
    const QUrl endpoint = QUrl::fromEncoded("https://api.github.com/repos/" + Repo.toUtf8() + "/releases/tags/"
                                            + QUrl::toPercentEncoding(tag));
    const QJsonObject release = Object(read(endpoint, MetadataLimit, {}));
    if (release.value("tag_name") != tag || release.value("draft").toBool(true)
        || release.value("prerelease").toBool(true))
        Fail("Automatic updates follow published stable releases.");
    const State current = ParseState(ReadMetadata(SafePath(root, ManifestName)));
    const QByteArray currentId = Hash(current.raw);
    const auto assets = release.value("assets").toArray();
    const Asset listing = FindAsset(assets, tag, CatalogName);
    if (listing.bytes > MetadataLimit)
        Fail("The update catalog is too large.");
    const QJsonObject catalog = Object(read(listing.url, listing.bytes, listing.digest));
    if (catalog.value("version") != tag || catalog.value("platform") != "windows"
        || catalog.value("architecture") != "x64" || catalog.value("schema").toInt() != 1)
        Fail("The update catalog does not belong to this Windows x64 release.");
    const QByteArray targetId = catalog.value("target").toString().toLatin1();
    if (targetId == currentId)
        Fail("This release is already installed.");

    QJsonObject selection;
    for (const auto& value : catalog.value("packages").toArray())
    {
        const auto entry = value.toObject();
        if (entry.value("from").toString().toLatin1() == currentId && entry.value("from_version") == current.version)
        {
            selection = entry;
            break;
        }
    }
    if (selection.isEmpty())
        Fail("No direct package is available for this installed build (" + current.version + ").");
    const Asset target = FindAsset(assets, tag, ReleaseManifestName);
    if (target.bytes > MetadataLimit || target.digest != targetId)
        Fail("The target manifest does not match this release.");
    const State desired = ParseState(read(target.url, target.bytes, target.digest));
    if (desired.version != tag)
        Fail("The target manifest identifies a different version.");
    const Asset package = FindAsset(assets, tag, selection.value("name").toString());
    if (package.bytes != selection.value("bytes").toInteger()
        || package.digest != selection.value("sha256").toString().toLatin1())
        Fail("The package does not match the published catalog.");

    Verify(root, current);
    const Plan plan = BuildPlan(root, current, desired);
    const qint64 margin = 8 * 1024 * 1024;
    const QStorageInfo disk(root), temporary(QDir::tempPath());
    if (!disk.isValid() || disk.isReadOnly() || !temporary.isValid() || temporary.isReadOnly()
        || package.bytes > temporary.bytesAvailable() - margin
        || plan.stagingBytes > disk.bytesAvailable() - margin
                               - (disk.rootPath() == temporary.rootPath() ? package.bytes : 0))
        Fail("There is not enough free space for the download, staged files and rollback.");
    return {tag, package.url, package.digest, currentId, targetId, package.bytes, plan};
}

QString DownloadPackage(const Offer& offer)
{
    QTemporaryFile package(QDir::temp().filePath("LCEUpdate-XXXXXX.lcepatch"));
    if (!package.open())
        Fail("Could not create a temporary file for the update.");
    TransferVerified(offer.packageUrl, package, offer.bytes, offer.packageHash, ValidHost);
    if (!package.flush())
        Fail("The temporary package could not be saved.");
    package.close();
    package.setAutoRemove(false);
    return package.fileName();
}
}
