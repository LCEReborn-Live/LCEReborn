#include "live/pc/PcNativeLive.hpp"
#include "live/pc/LiveIce.hpp"
#include "live/pc/LiveProfile.hpp"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>

#include <cstdio>

namespace
{
QJsonObject Account(const QString& id, QChar digit, bool owner)
{
    return {{"id", id},
            {"uuid", QString(32, digit)},
            {"username", "TestAccount"},
            {"token", QString(64, 'a')},
            {"owner", owner}};
}

bool RunCase(const QTemporaryDir& directory, const QByteArray& payload, int expectedExitCode)
{
    QProcess process;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert("LCE_NATIVE_LIVE_SESSION", "1");
    environment.insert("LCE_LIVE_DIR", directory.path());
    process.setProcessEnvironment(environment);
    process.start(QCoreApplication::applicationFilePath(), {"--game"});
    if (!process.waitForStarted(3000))
        return false;
    if (process.write(payload) != payload.size())
        return false;
    process.closeWriteChannel();
    return process.waitForFinished(7000) && process.exitStatus() == QProcess::NormalExit
           && process.exitCode() == expectedExitCode && process.readAllStandardOutput().isEmpty()
           && process.readAllStandardError().isEmpty();
}

bool VerifyResponses()
{
    using PcNativeLive::AccountState;
    using PcNativeLive::VerifyAccountResponse;
    const QByteArray verified = R"({"id":1,"username":"TestAccount"})";
    const QByteArray stringId = R"({"id":"1","username":"TestAccount"})";
    return VerifyAccountResponse(200, true, verified, "1", "TestAccount") == AccountState::Ready
           && VerifyAccountResponse(200, true, stringId, "1", "TestAccount") == AccountState::Ready
           && VerifyAccountResponse(200, true, verified, "2", "TestAccount") == AccountState::Expired
           && VerifyAccountResponse(200, true, verified, "1", "OtherAccount") == AccountState::Expired
           && VerifyAccountResponse(401, false, {}, "1", "TestAccount") == AccountState::Expired
           && VerifyAccountResponse(403, false, {}, "1", "TestAccount") == AccountState::Expired
           && VerifyAccountResponse(429, false, {}, "1", "TestAccount") == AccountState::Unavailable
           && VerifyAccountResponse(200, false, verified, "1", "TestAccount") == AccountState::Unavailable
           && VerifyAccountResponse(200, true, R"({"id":1})", "1", "TestAccount") == AccountState::Unavailable;
}

QByteArray Message(const QJsonArray& accounts)
{
    return QJsonDocument(QJsonObject{{"version", 1}, {"accounts", accounts}}).toJson(QJsonDocument::Compact) + '\n';
}
}

int main(int argc, char** argv)
{
    if (argc == 2 && QByteArray(argv[1]) == "--game")
    {
        PcNativeLive::Session session;
        if (!session.Start(argv[0]))
            return 2;
        QFile state(qEnvironmentVariable("LCE_LIVE_DIR") + "/accounts/" + QString(32, 'b') + "/auth.state");
        for (int attempt = 0; attempt < 200; ++attempt)
        {
            if (state.open(QIODevice::ReadOnly))
                return state.readAll() == "expired" ? 0 : 3;
            QThread::msleep(10);
        }
        return 4;
    }

    QCoreApplication app(argc, argv);
    const auto accepted = PcNativeLive::AcceptedIceServers(
        QJsonArray{"stun:stun.l.google.com:19302", "turn:relay.example:3478", "invalid", "stun:stun.cloudflare.com:3478"});
    if (accepted != QJsonArray{"stun:stun.l.google.com:19302", "stun:stun.cloudflare.com:3478"})
    {
        std::fprintf(stderr, "Native ICE server forwarding filter failed\n");
        return 1;
    }
    if (app.arguments().size() == 6 && app.arguments()[1] == "--peer")
    {
        const int port = app.arguments()[2].toUShort();
        QFile input;
        if (!port || !input.open(stdin, QIODevice::ReadOnly))
            return 2;
        const auto token = input.readLine(80).trimmed();
        if (token.size() != 64)
            return 2;
        PcNativeLive::Api api(QUrl(QString("http://127.0.0.1:%1").arg(port)), token, nullptr);
        api.SetDiagnostics(QDir(app.arguments()[3]));
        PcNativeLive::Worlds worlds(api, QDir(app.arguments()[3]), app.arguments()[4], app.arguments()[5], nullptr);
        PcNativeLive::LiveProfile profile(api, QDir(app.arguments()[3]), "testprofile", &worlds, nullptr);
        return app.exec();
    }
    QTemporaryDir directory;
    QFile revoked(directory.filePath("revoked-accounts.txt"));
    if (!directory.isValid() || !revoked.open(QIODevice::WriteOnly) || revoked.write("1\n") != 2)
        return 1;
    revoked.close();

    const auto owner = Account("1", 'b', true);
    auto malformed = owner;
    malformed.insert("token", QString(64, 'a') + '\n');
    if (!VerifyResponses() || !RunCase(directory, "malformed\n", 2)
        || !RunCase(directory, Message({owner, Account("1", 'c', false)}), 2)
        || !RunCase(directory, Message({owner, Account("2", 'b', false)}), 2)
        || !RunCase(directory, Message({owner, Account("2", 'c', true)}), 2)
        || !RunCase(directory, Message({malformed}), 2) || !RunCase(directory, Message({owner}), 2))
    {
        std::fprintf(stderr, "Native Live session handoff or revocation failed\n");
        return 1;
    }
    std::puts("Native Live session handoff and revocation passed");
    return 0;
}
