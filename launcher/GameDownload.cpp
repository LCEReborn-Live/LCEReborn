#include "GameDownload.hpp"
#include "GameArchive.hpp"
#include "LauncherPaths.hpp"

#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QTextDocumentFragment>
#include <QTimer>
#include <QUrlQuery>
#include <memory>

namespace
{
using GameArchive::Progress;

bool DriveHost(const QString& host)
{
    return host == "drive.google.com" || host == "docs.google.com" || host == "drive.usercontent.google.com";
}

QString Attribute(const QString& tag, const QString& name)
{
    const QRegularExpression regex("\\b" + name + R"(\s*=\s*(["'])(.*?)\1)", QRegularExpression::CaseInsensitiveOption);
    return QTextDocumentFragment::fromHtml(regex.match(tag).captured(2)).toPlainText();
}

QUrl Confirmation(const QByteArray& body, const QString& id)
{
    const QString html = QString::fromUtf8(body);
    QRegularExpression forms(R"(<form\b[^>]*>[\s\S]*?</form>)", QRegularExpression::CaseInsensitiveOption);
    auto formIter = forms.globalMatch(html);
    while (formIter.hasNext())
    {
        const QString form = formIter.next().captured();
        const QString tag = form.left(form.indexOf('>') + 1);
        if (Attribute(tag, "id") != "download-form")
            continue;
        QUrl url = QUrl("https://drive.google.com").resolved(QUrl(Attribute(tag, "action")));
        if (url.scheme() != "https" || !url.userInfo().isEmpty() || !DriveHost(url.host())
            || (url.path() != "/uc" && url.path() != "/download"))
            break;
        QUrlQuery query(url);
        QRegularExpression inputs(R"(<input\b[^>]*>)", QRegularExpression::CaseInsensitiveOption);
        auto fields = inputs.globalMatch(form);
        const QStringList allowed{"id", "export", "confirm", "uuid", "resourcekey"};
        while (fields.hasNext())
        {
            const auto input = fields.next().captured();
            const auto name = Attribute(input, "name");
            if (allowed.contains(name))
            {
                query.removeAllQueryItems(name);
                query.addQueryItem(name, Attribute(input, "value"));
            }
        }
        if (query.queryItemValue("id") != id || query.queryItemValue("export") != "download"
            || query.queryItemValue("confirm").isEmpty())
            break;
        url.setQuery(query);
        return url;
    }
    throw QString("Google Drive did not return a valid confirmation for this archive.");
}

bool AllowedUrl(const QUrl& url)
{
#ifdef LCE_INSTALLER_LOOPBACK_TEST
    if (url.scheme() == "http" && url.host() == "127.0.0.1" && url.userInfo().isEmpty())
        return true;
#endif
    return url.isValid() && url.scheme() == "https" && !url.host().isEmpty() && url.userInfo().isEmpty();
}

bool Fetch(QNetworkAccessManager& net, QUrl url, QFile& part, qint64 offset, qint64 size, const Progress& progress)
{
    QString id;
    if (DriveHost(url.host()))
    {
        QUrlQuery old(url);
        id = QRegularExpression(R"(^/file/d/([\w-]+))").match(url.path()).captured(1);
        if (id.isEmpty())
            id = old.queryItemValue("id");
        if (!id.isEmpty())
        {
            url = QUrl("https://drive.google.com/uc");
            QUrlQuery q;
            q.addQueryItem("export", "download");
            q.addQueryItem("id", id);
            if (old.hasQueryItem("resourcekey"))
                q.addQueryItem("resourcekey", old.queryItemValue("resourcekey"));
            url.setQuery(q);
        }
    }
    for (int redirects = 0; redirects < 10; ++redirects)
    {
        GameArchive::CheckCancelled();
        if (!AllowedUrl(url)
            || (!id.isEmpty() && !DriveHost(url.host()) && !url.host().endsWith(".googleusercontent.com")))
            throw QString("Unexpected download redirect.");
        QNetworkRequest request(url);
        request.setTransferTimeout(60000);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        request.setRawHeader("User-Agent", "LCEReborn-Live-Installer/1");
        request.setRawHeader("Accept-Encoding", "identity");
        if (offset)
            request.setRawHeader("Range", "bytes=" + QByteArray::number(offset) + "-");
        std::unique_ptr<QNetworkReply> reply(net.get(request));
        reply->setReadBufferSize(256 * 1024);
        QEventLoop loop;
        QTimer interrupt;
        QObject::connect(&interrupt, &QTimer::timeout, &loop, [&] {
            if (QThread::currentThread()->isInterruptionRequested())
                reply->abort();
        });
        interrupt.start(100);
        QObject::connect(reply.get(), &QNetworkReply::finished, &loop, &QEventLoop::quit);
        // All exceptions leave through this worker function, never through a Qt callback.
        QObject::connect(reply.get(), &QIODevice::readyRead, &loop, &QEventLoop::quit);
        bool started = false;
        QByteArray html;
        bool page = false;
        for (;;)
        {
            if (!reply->bytesAvailable() && !reply->isFinished())
                loop.exec();
            GameArchive::CheckCancelled();
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (status >= 300 && status < 400)
            {
                const auto target = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
                if (target.isEmpty())
                    throw QString("Invalid download redirect.");
                url = url.resolved(target);
                break;
            }
            if (status != 200 && status != 206)
            {
                if (!status && reply->isFinished() && reply->error() != QNetworkReply::NoError)
                    return false;
                throw QString("The download server returned HTTP %1.").arg(status);
            }
            page =
                reply->header(QNetworkRequest::ContentTypeHeader).toString().contains("text/html", Qt::CaseInsensitive);
            if (page)
            {
                html += reply->readAll();
                if (id.isEmpty() || html.size() > 256 * 1024)
                    throw QString("The download returned a web page instead of a ZIP.");
            }
            else
            {
                if (!started)
                {
                    if (status == 200)
                        offset = 0;
                    else if (reply->rawHeader("Content-Range")
                             != "bytes " + QByteArray::number(offset) + "-" + QByteArray::number(size - 1) + "/"
                                    + QByteArray::number(size))
                        throw QString("Invalid download resume range.");
                    if (reply->hasRawHeader("Content-Length")
                        && reply->rawHeader("Content-Length").toLongLong() != size - offset)
                        throw QString("The archive size has changed.");
                    GameArchive::CheckSpace(QFileInfo(part).dir(), size - offset);
                    if (!part.open(QIODevice::WriteOnly | (offset ? QIODevice::Append : QIODevice::Truncate)))
                        throw QString("Cannot write the download.");
                    started = true;
                }
                const auto block = reply->readAll();
                if (block.size() > size - offset || part.write(block) != block.size())
                    throw QString("Invalid size or write failure during download.");
                offset += block.size();
                progress("Downloading", offset, size);
            }
            if (!reply->isFinished())
                continue;
            if (started)
            {
                if (!part.flush())
                    throw QString("Cannot save download.");
                part.close();
            }
            if (reply->error() != QNetworkReply::NoError)
                return false;
            if (page)
            {
                url = Confirmation(html, id);
                break;
            }
            return offset == size;
        }
    }
    throw QString("Too many download redirects.");
}

bool Matches(QFile& file, qint64 size, const QString& digest, const Progress& progress)
{
    if (!file.exists() || file.size() != size || !file.open(QIODevice::ReadOnly))
        return false;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray data(256 * 1024, Qt::Uninitialized);
    for (;;)
    {
        GameArchive::CheckCancelled();
        const qint64 bytes = file.read(data.data(), data.size());
        if (bytes < 0)
            throw QString("Cannot verify the download.");
        if (!bytes)
            break;
        hash.addData(QByteArrayView(data.constData(), bytes));
        progress("Verifying", file.pos(), size);
    }
    file.close();
    return hash.result().toHex() == digest.toLatin1();
}

QString Install(const QJsonObject& source, const QString& cache, QNetworkAccessManager& net, const Progress& progress)
{
    const auto hash = source.value("sha256").toString();
    const auto size = source.value("size").toInteger(-1);
    const auto unpacked = source.value("unpackedBytes").toInteger(-1);
    const QUrl url(source.value("url").toString());
    const int version = source.value("version").toInt(-1);
    if (!AllowedUrl(url) || !QRegularExpression("^[a-f0-9]{64}\\z").match(hash).hasMatch() || size <= 0
        || size > (64LL << 30) || unpacked <= 0 || unpacked > (128LL << 30) || version < 0
        || source.value("titleId").toString().compare("00050000101D9D00", Qt::CaseInsensitive) != 0)
        throw QString("Invalid game download configuration.");
    QDir folder(QDir(cache).filePath(hash));
    if (!folder.mkpath("."))
        throw QString("Cannot create the game download cache.");
    QLockFile lock(folder.filePath("download.lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock())
        throw QString("Another game download is already running.");
    QFile archive(folder.filePath("archive.zip"));
    if (!Matches(archive, size, hash, progress))
    {
        if (archive.exists() && !archive.remove())
            throw QString("Cannot replace the cached archive.");
        QFile partial(folder.filePath("archive.zip.part"));
        if (partial.size() > size && !partial.remove())
            throw QString("Cannot reset the partial download.");
        for (int attempt = 0; partial.size() < size; ++attempt)
        {
            if (attempt == 3)
                throw QString("The download was interrupted. Try again to resume.");
            if (Fetch(net, url, partial, partial.size(), size, progress))
                break;
        }
        if (!Matches(partial, size, hash, progress))
        {
            partial.remove();
            throw QString("The archive failed its SHA-256 check. Try the download again.");
        }
        if (!partial.rename(archive.fileName()))
            throw QString("Cannot save the verified archive.");
    }
    return GameArchive::Extract(folder, hash, unpacked, version, progress);
}
}

GameDownload::GameDownload(QObject* parent) : QObject(parent)
{
}
GameDownload::~GameDownload()
{
    Cancel();
    if (worker)
    {
        worker->wait();
        delete worker;
    }
}
void GameDownload::Cancel()
{
    if (worker)
        worker->requestInterruption();
}

void GameDownload::Start()
{
    if (worker)
        return;
    const auto manifest = LauncherPaths::ResourcesDir() + "/game-downloads.json";
    const auto cache = LauncherPaths::DataDir() + "/downloads/game-files";
    worker = QThread::create([this, manifest, cache] {
        try
        {
            QFile file(manifest);
            if (!file.open(QIODevice::ReadOnly) || file.size() > 65536)
                throw QString("Game download configuration is missing.");
            const auto entries = QJsonDocument::fromJson(file.readAll()).object();
            if (entries.value("schema").toInt() != 1)
                throw QString("Invalid game download configuration.");
            QNetworkAccessManager net;
            for (const QString& key : {QString("base"), QString("update")})
            {
                GameArchive::CheckCancelled();
                const QString name = key == "base" ? "Base game" : "Update 688";
                emit Progress("Connecting to " + name + "...", 0, 0);
                QElapsedTimer clock;
                clock.start();
                QString previous;
                const auto root = Install(entries.value(key).toObject(), cache, net,
                                          [&](const QString& phase, qint64 done, qint64 total) {
                                              if (clock.elapsed() < 150 && phase == previous && done != total)
                                                  return;
                                              previous = phase;
                                              clock.restart();
                                              emit Progress(QString("%1 %2: %3 / %4 GB")
                                                                .arg(phase, name)
                                                                .arg(done / 1e9, 0, 'f', 2)
                                                                .arg(total / 1e9, 0, 'f', 2),
                                                            done, total);
                                          });
                emit Ready(key, root);
            }
            emit Finished(true, {});
        }
        catch (const QString& error)
        {
            emit Finished(false, error);
        }
    });
    worker->start();
}
