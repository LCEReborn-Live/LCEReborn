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
#ifdef Q_OS_LINUX
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <cstdio>
#include <unistd.h>
#include <zlib.h>
#endif

#include <stdexcept>

namespace PartialUpdate
{
namespace
{
const QString Repo = "LCEReborn-Live/LCEReborn";
const QString Prefix = '/' + Repo + "/releases/tag/";
const QString ManifestTag = "update-manifests";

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
                      const std::function<bool(const QUrl&)>& allowed, qint64 offset, qint64 total)
{
    if (!allowed(url) || limit <= 0 || offset < 0 || (total && (limit > total || offset > total - limit)))
        Fail("The release contains an invalid download URL or size.");
    QNetworkAccessManager network;
    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", "LCEReborn-Launcher");
    request.setRawHeader("Accept", url.host() == "api.github.com" ? "application/vnd.github+json"
                                                               : "application/octet-stream");
    QByteArray range;
    if (total)
    {
        range = QByteArray::number(offset) + '-' + QByteArray::number(offset + limit - 1);
        request.setRawHeader("Range", "bytes=" + range);
        request.setRawHeader("Accept-Encoding", "identity");
    }
    request.setTransferTimeout(30000);
    request.setMaximumRedirectsAllowed(4);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
    QNetworkReply* reply = network.get(request);
    reply->setReadBufferSize(1024 * 1024);
    QEventLoop loop;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 received = 0;
    bool saved = true;
    const auto validRange = [&] {
        return !total || (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 206
                          && reply->rawHeader("Content-Range") == "bytes " + range + '/' + QByteArray::number(total));
    };
    const auto drain = [&] {
        const QByteArray bytes = reply->readAll();
        if (!saved || bytes.isEmpty())
            return;
        if (!validRange() || bytes.size() > limit - received || destination.write(bytes) != bytes.size())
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
    const int maximumMinutes = limit > 256 * 1024 * 1024 ? 120 : 10;
    QTimer::singleShot(maximumMinutes * 60 * 1000, reply, &QNetworkReply::abort);
    if (!reply->isFinished())
        loop.exec();
    drain();
    if (!saved || reply->error() != QNetworkReply::NoError)
        Fail("Download interrupted or could not be saved: " + reply->errorString());
    if ((total && (!validRange() || received != limit))
        || (!expected.isEmpty() && (received != limit || hash.result().toHex() != expected)))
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

QJsonObject ReadRelease(const QUrl& releasePage, const QString& tag,
                        const std::function<QByteArray(const QUrl&, qint64, const QByteArray&)>& read)
{
    if (!IsOfficialReleasePage(releasePage))
        Fail("The update must come from the official GitHub release.");
    const QUrl endpoint = QUrl::fromEncoded("https://api.github.com/repos/" + Repo.toUtf8() + "/releases/tags/"
                                            + QUrl::toPercentEncoding(tag));
    const QJsonObject release = Object(read(endpoint, MetadataLimit, {}));
    if (release.value("tag_name") != tag || release.value("draft").toBool(true)
        || release.value("prerelease").toBool(true))
        Fail("Automatic updates follow published stable releases.");
    return release;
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
    const QString tag = releasePage.path().mid(Prefix.size());
    const QJsonObject release = ReadRelease(releasePage, tag, read);
    const State current = ParseState(ReadMetadata(SafePath(root, ManifestName)));
    const QByteArray currentId = Hash(current.raw);
    const auto assets = release.value("assets").toArray();
    const auto metadata = ReadRelease(QUrl("https://github.com/" + Repo + "/releases/tag/" + ManifestTag),
                                      ManifestTag, read).value("assets").toArray();
    const Asset listing = FindAsset(metadata, ManifestTag, tag + "--" + QString(ReleasePrefix) + "-Updates.json");
    if (listing.bytes > MetadataLimit)
        Fail("The update catalog is too large.");
    const QJsonObject catalog = Object(read(listing.url, listing.bytes, listing.digest));
    if (catalog.value("version") != tag || catalog.value("platform") != Platform
        || catalog.value("architecture") != Architecture || catalog.value("schema").toInt() != 1)
        Fail("The update catalog is for a different release, platform or architecture.");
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
    const Asset target = FindAsset(metadata, ManifestTag, tag + "--" + QString(ReleasePrefix) + "-Install.json");
    if (target.bytes > MetadataLimit || target.digest != targetId)
        Fail("The target manifest does not match this release.");
    const State desired = ParseState(read(target.url, target.bytes, target.digest));
    if (desired.version != tag)
        Fail("The target manifest identifies a different version.");
    const QString packageName = selection.value("name").toString();
    bool archived = false;
    for (const auto& value : metadata)
        if (value.toObject().value("name").toString() == packageName)
            archived = true;
    const Asset package = archived ? FindAsset(metadata, ManifestTag, packageName)
                                   : FindAsset(assets, tag, packageName);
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

FullOffer FindFullOffer(const QUrl& releasePage, FullPackage package)
{
    return FindFullOffer(releasePage, package, Read);
}

FullOffer FindFullOffer(const QUrl& releasePage, FullPackage package,
                       const std::function<QByteArray(const QUrl&, qint64, const QByteArray&)>& read)
{
    const QString tag = releasePage.path().mid(Prefix.size());
    const QString version = tag.startsWith('v') ? tag.mid(1) : tag;
    const auto assets = ReadRelease(releasePage, tag, read).value("assets").toArray();
#ifdef Q_OS_WIN
    const QString name = package == FullPackage::Installer ? "LCEReborn-Live-Installer-" + version + ".exe"
                                                          : "LCEReborn-Live-Portable-" + version + ".zip";
#else
    const QString arch = QString(Architecture) == "arm64" ? "-ARM64" : "";
    const QString name = package == FullPackage::AppImage ? "LCEReborn-Live-Linux" + arch + '-' + version + ".AppImage"
        : "LCEReborn-Live-Linux-Portable" + arch + '-' + version + ".tar.gz";
#endif
    const Asset asset = FindAsset(assets, tag, name);
    return {tag, asset.url, asset.digest, asset.bytes};
}

QString DownloadFullPackage(const FullOffer& offer, FullPackage kind)
{
    const QStorageInfo disk(QDir::tempPath());
    if (!disk.isValid() || disk.isReadOnly() || offer.bytes > disk.bytesAvailable() - 8 * 1024 * 1024)
        Fail("There is not enough space for the full download.");
    const QString name = kind == FullPackage::Installer ? "LCEFull-XXXXXX.exe" : "LCEFull-XXXXXX.archive";
    QTemporaryFile package(QDir::temp().filePath(name));
    if (!package.open())
        Fail("Could not create a temporary file for the full update.");
    TransferVerified(offer.url, package, offer.bytes, offer.digest, ValidHost);
    if (!package.flush())
        Fail("The downloaded package could not be saved.");
    package.close();
    package.setAutoRemove(false);
    return package.fileName();
}

#ifdef Q_OS_LINUX
namespace
{
constexpr qint64 ImageBlockSize = 128 * 1024;
constexpr qint64 MaxImageSize = 2LL * 1024 * 1024 * 1024;

QByteArray ImageHash(QFile& file)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.seek(0) || !hash.addData(&file))
        Fail("Could not read the AppImage.");
    return hash.result().toHex();
}

QByteArray BlockHash(const uchar* bytes, qint64 size)
{
    return QCryptographicHash::hash(QByteArrayView(reinterpret_cast<const char*>(bytes), size),
                                    QCryptographicHash::Sha256).toHex();
}

QHash<QByteArray, qint64> FindImageBlocks(QFile& image, const QJsonArray& blocks, qint64 targetSize)
{
    const qint64 size = image.size();
    const auto* data = image.map(0, size);
    if (!data)
        Fail("Could not map the installed AppImage.");
    QHash<quint32, QSet<QByteArray>> wanted;
    for (qsizetype index = 0; index < targetSize / ImageBlockSize; ++index)
    {
        const auto block = blocks.at(index).toArray();
        wanted[quint32(block.at(0).toInteger())].insert(block.at(1).toString().toLatin1());
    }
    QHash<QByteArray, qint64> found;
    const qint64 last = size - ImageBlockSize;
    constexpr quint32 modulus = 65521;
    // Slide the Adler-32 window to find blocks even when earlier content shifted.
    for (qint64 offset = 0; offset <= last && !wanted.isEmpty();)
    {
        const auto checksum = quint32(adler32(1, data + offset, ImageBlockSize));
        quint32 a = checksum & 0xffff, b = checksum >> 16;
        for (;;)
        {
            const auto candidates = wanted.find((b << 16) | a);
            if (candidates != wanted.end())
            {
                const auto digest = BlockHash(data + offset, ImageBlockSize);
                if (candidates->remove(digest))
                {
                    found.insert(digest, offset);
                    if (candidates->isEmpty())
                        wanted.erase(candidates);
                    offset += ImageBlockSize;
                    break;
                }
            }
            if (offset == last)
            {
                ++offset;
                break;
            }
            const quint32 outgoing = data[offset];
            a = (a + modulus - outgoing + data[offset + ImageBlockSize]) % modulus;
            b = (b + modulus + a - 1 - (ImageBlockSize * outgoing) % modulus) % modulus;
            ++offset;
        }
    }
    const qint64 tail = targetSize % ImageBlockSize;
    if (tail > 0 && size >= tail)
    {
        const auto digest = BlockHash(data + size - tail, tail);
        if (digest == blocks.last().toArray().at(1).toString().toLatin1())
            found.insert(digest, size - tail);
    }
    image.unmap(const_cast<uchar*>(data));
    return found;
}
}

ImageOffer PlanImage(const QString& path, const QByteArray& manifest, const QString& tag, const QUrl& url,
                     qint64 size, const QByteArray& digest)
{
    const auto record = Object(manifest);
    if (record.value("schema").toInt() != 1 || record.value("version") != tag
        || record.value("architecture") != Architecture || record.value("block_size").toInteger() != ImageBlockSize
        || record.value("bytes").toInteger() != size || size <= 0 || size > MaxImageSize
        || !ValidHash(digest) || record.value("sha256").toString().toLatin1() != digest)
        Fail("The AppImage manifest does not match this release.");
    const auto blocks = record.value("blocks").toArray();
    if (blocks.size() != (size + ImageBlockSize - 1) / ImageBlockSize)
        Fail("The AppImage manifest has the wrong number of blocks.");
    for (const auto& value : blocks)
    {
        const auto block = value.toArray();
        if (block.size() != 2 || block.at(0).toInteger(-1) < 0 || block.at(0).toInteger() > 0xffffffffLL
            || !ValidHash(block.at(1).toString().toLatin1()))
            Fail("Invalid AppImage manifest block.");
    }
    const QFileInfo original(path);
    const auto root = original.canonicalPath();
    const QStorageInfo storage(root);
    QFile image(original.canonicalFilePath());
    if (original.isSymLink() || !original.isFile() || !original.isExecutable() || original.size() > MaxImageSize
        || !image.open(QIODevice::ReadOnly) || !QFileInfo(root).isWritable())
        Fail("The current AppImage cannot be updated in its folder.");
    if (!storage.isValid() || storage.isReadOnly() || storage.bytesAvailable() < size + 8 * 1024 * 1024)
        Fail("There is not enough space to stage the new AppImage.");
    const auto sourceHash = ImageHash(image);
    if (sourceHash == digest)
        Fail("This AppImage is already up to date.");
    const auto found = FindImageBlocks(image, blocks, size);
    ImageOffer offer{tag, image.fileName(), url, sourceHash, digest, size, 0, {}};
    for (const auto& value : blocks)
    {
        const qint64 remaining = size - offer.localOffsets.size() * ImageBlockSize;
        const auto offset = found.value(value.toArray().at(1).toString().toLatin1(), -1);
        offer.localOffsets.append(offset);
        if (offset < 0)
            offer.bytes += qMin(remaining, ImageBlockSize);
    }
    if (offer.bytes >= size)
        Fail("This AppImage has no reusable blocks. Download the full AppImage.");
    return offer;
}

ImageOffer FindImageOffer(const QString& path, const QUrl& releasePage)
{
    const QString tag = releasePage.path().mid(Prefix.size());
    const auto assets = ReadRelease(releasePage, tag, Read).value("assets").toArray();
    const auto metadata = ReadRelease(QUrl("https://github.com/" + Repo + "/releases/tag/" + ManifestTag),
                                      ManifestTag, Read).value("assets").toArray();
    const auto listing = FindAsset(metadata, ManifestTag, tag + "--" + QString(ReleasePrefix) + "-AppImage.json");
    if (listing.bytes > MetadataLimit)
        Fail("The AppImage manifest is too large.");
    const auto manifest = Read(listing.url, listing.bytes, listing.digest);
    const auto name = Object(manifest).value("asset").toString();
    const QString suffix = QString(Architecture) == "arm64" ? "-ARM64" : "";
    const auto expected = "LCEReborn-Live-Linux" + suffix + '-' + (tag.startsWith('v') ? tag.mid(1) : tag) + ".AppImage";
    if (name != expected)
        Fail("The AppImage manifest names a different release asset.");
    const auto image = FindAsset(assets, tag, name);
    return PlanImage(path, manifest, tag, image.url, image.bytes, image.digest);
}

void ApplyImage(const ImageOffer& offer)
{
    ApplyImage(offer, [&offer](QIODevice& file, qint64 offset, qint64 size) {
        TransferVerified(offer.url, file, size, {}, ValidHost, offset, offer.size);
    });
}

void ApplyFullImage(const QString& path, const FullOffer& offer)
{
    ApplyFullImage(path, offer, [&offer](QIODevice& file) {
        TransferVerified(offer.url, file, offer.bytes, offer.digest, ValidHost);
    });
}

void ApplyFullImage(const QString& path, const FullOffer& offer, const std::function<void(QIODevice&)>& download)
{
    const QFileInfo original(path);
    QFile image(original.canonicalFilePath());
    const QStorageInfo disk(original.absolutePath());
    if (original.isSymLink() || !original.isFile() || !original.isExecutable() || !image.open(QIODevice::ReadOnly))
        Fail("The current AppImage cannot be updated in its folder.");
    if (!disk.isValid() || disk.isReadOnly() || offer.bytes > disk.bytesAvailable() - 8 * 1024 * 1024)
        Fail("There is not enough space to stage the full AppImage.");
    const auto current = ImageHash(image);
    if (current == offer.digest)
        return;
    const ImageOffer replacement{offer.version, image.fileName(), offer.url, current, offer.digest,
                                 offer.bytes, offer.bytes, {}};
    ApplyImage(replacement, [&download](QIODevice& file, qint64, qint64) { download(file); });
}

void ApplyImage(const ImageOffer& offer, const std::function<void(QIODevice&, qint64, qint64)>& download)
{
    QFile source(offer.path);
    QTemporaryFile target(QFileInfo(offer.path).absolutePath() + "/.lce-image-XXXXXX");
    if (!source.open(QIODevice::ReadOnly) || !target.open())
        Fail("Could not read or stage the AppImage.");
    const auto permissions = source.permissions();
    if (offer.localOffsets.isEmpty())
        download(target, 0, offer.size);
    for (qsizetype index = 0; index < offer.localOffsets.size();)
    {
        const qint64 start = index * ImageBlockSize;
        const qint64 offset = offer.localOffsets.at(index++);
        if (offset >= 0)
        {
            const qint64 length = qMin(ImageBlockSize, offer.size - start);
            if (!source.seek(offset))
                Fail("Could not locate a reusable AppImage block.");
            const auto block = source.read(length);
            if (block.size() != length || target.write(block) != length)
                Fail("Could not copy a reusable AppImage block.");
        }
        else
        {
            while (index < offer.localOffsets.size() && offer.localOffsets.at(index) < 0)
                ++index;
            download(target, start, qMin(offer.size, index * ImageBlockSize) - start);
        }
    }
    if (target.size() != offer.size || !target.setPermissions(permissions) || !target.flush()
        || ImageHash(target) != offer.targetHash || ::fsync(target.handle()) != 0)
        Fail("The staged AppImage does not match the release or could not be saved.");

    QFile current(offer.path);
    if (QFileInfo(offer.path).isSymLink() || !current.open(QIODevice::ReadOnly)
        || ImageHash(current) != offer.sourceHash)
        Fail("The AppImage changed while the update was downloading.");
    if (::rename(QFile::encodeName(target.fileName()).constData(), QFile::encodeName(offer.path).constData()) != 0)
        Fail("Could not replace the AppImage.");
}
#endif
}
