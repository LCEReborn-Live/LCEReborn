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
    if (args.size() != 5)
        return 2;
    try
    {
        if (args[1] == "--plan")
        {
            const QDir assets(args[3]);
            const auto offer = PartialUpdate::FindOffer(args[2],
                QUrl("https://github.com/LCEReborn-Live/LCEReborn/releases/tag/" + args[4]),
                [&](const QUrl& url, qint64 limit, const QByteArray& hash) {
                    const QString name = url.host() == "api.github.com" ? "release.json" : url.fileName();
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
