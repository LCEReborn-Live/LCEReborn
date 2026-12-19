#include "../../launcher/PartialUpdateDownload.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSaveFile>

#include <cstdio>
#include <exception>
#include <stdexcept>

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    try
    {
        if (args.size() == 6 && args[1] == "--portable")
        {
            PartialUpdate::ApplyPortable(args[2], args[3], args[4].toLatin1(), args[5]);
            return 0;
        }
#ifdef Q_OS_LINUX
        if (args.size() == 7 && args[1] == "--apply")
        {
            PartialUpdate::Apply(args[2], args[3], args[4].toLatin1(), args[5].toLatin1(), args[6].toLatin1());
            return 0;
        }
        if (args.size() == 3 && args[1] == "--recover")
        {
            PartialUpdate::Recover(args[2]);
            return 0;
        }
        if (args.size() == 8 && args[1] == "--appimage")
        {
            const QUrl url(args[5]);
            const auto image = PartialUpdate::PlanImage(args[2], PartialUpdate::ReadMetadata(args[3]),
                                                        args[4], url, args[6].toLongLong(), args[7].toLatin1());
            PartialUpdate::ApplyImage(image, [&](QIODevice& file, qint64 offset, qint64 length) {
                PartialUpdate::TransferVerified(url, file, length, {},
                    [](const QUrl& request) { return request.scheme() == "http" && request.host() == "127.0.0.1"; },
                    offset, image.size);
            });
            std::printf("%lld\n", static_cast<long long>(image.bytes));
            return 0;
        }
        if (args.size() == 7 && args[1] == "--full-appimage")
        {
            const PartialUpdate::FullOffer offer{args[3], QUrl(args[4]), args[6].toLatin1(), args[5].toLongLong()};
            PartialUpdate::ApplyFullImage(args[2], offer, [&](QIODevice& file) {
                PartialUpdate::TransferVerified(offer.url, file, offer.bytes, offer.digest,
                    [](const QUrl& request) { return request.scheme() == "http" && request.host() == "127.0.0.1"; });
            });
            return 0;
        }
#endif
        if (args.size() != 5)
            return 2;
        if (args[1] == "--plan")
        {
            const QDir assets(args[3]);
            const auto offer = PartialUpdate::FindOffer(args[2],
                QUrl("https://github.com/LCEReborn-Live/LCEReborn/releases/tag/" + args[4]),
                [&](const QUrl& url, qint64 limit, const QByteArray& hash) {
                    const QString name = url.host() == "api.github.com"
                        ? (url.path().endsWith("/update-manifests") ? "manifests-release.json" : "release.json")
                        : url.fileName();
                    QFile file(assets.filePath(name));
                    if (!file.open(QIODevice::ReadOnly) || file.size() > limit)
                        throw std::runtime_error("Unexpected metadata request.");
                    const QByteArray bytes = file.readAll();
                    if (!hash.isEmpty() && (bytes.size() != limit || PartialUpdate::Hash(bytes) != hash))
                        throw std::runtime_error("Metadata checksum mismatch.");
                    return bytes;
                });
            std::printf("%lld\n", static_cast<long long>(offer.bytes));
            return 0;
        }
        QSaveFile file(args[2]);
        if (!file.open(QIODevice::WriteOnly))
            return 2;
        PartialUpdate::TransferVerified(QUrl(args[1]), file, args[3].toLongLong(), args[4].toLatin1(),
            [](const QUrl& url) { return url.scheme() == "http" && url.host() == "127.0.0.1"; });
        return file.commit() ? 0 : 2;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
