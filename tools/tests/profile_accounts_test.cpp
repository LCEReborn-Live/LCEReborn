#include "../../launcher/Profiles.hpp"
#include "../../launcher/ProfileDialog.hpp"
#include "../../launcher/Theme.hpp"
#include <QFontDatabase>
#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTemporaryDir>
#include <QDir>
#include <cstdio>
#ifdef Q_OS_MACOS
#include "../../launcher/MacKeychain.hpp"
#include <QUuid>
#endif
#ifdef Q_OS_WIN
#include <windows.h>
#include <wincrypt.h>
#endif
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main(int argc, char** argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
#ifdef Q_OS_WIN
    QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR") + "/Fonts/segoeui.ttf");
#endif
    ApplyTheme(app);
    QTemporaryDir folder;
    CHECK(folder.isValid());
    const QString file = folder.filePath("profiles.json");
    QFile legacy(file);
    CHECK(legacy.open(QIODevice::WriteOnly));
    legacy.write(R"({"version":1,"selected":"old","profiles":[{"id":"old","name":"Original","username":"PlayerOne","uuid":"0123456789abcdef0123456789abcdef","splitScreen":true,"joinPrompt":false}]})");
    legacy.close();
    ProfileStore store(file);
    QString error;
    CHECK(store.Load(&error));
    const Profile original = *store.Selected();
    CHECK(original.id == "old" && !original.live && original.uuid == "0123456789abcdef0123456789abcdef");
    Profile live = original; live.live = true; live.accountId = "42";
    store.Put(live); CHECK(store.Save(&error)); CHECK(store.Load(&error));
    CHECK(store.Selected()->uuid == original.uuid && store.Selected()->accountId == "42");
    live = *store.Selected(); live.live = false; store.Put(live);
    CHECK(store.Save(&error)); CHECK(store.Load(&error));
    CHECK(store.Selected()->uuid == original.uuid && store.Selected()->id == original.id);
    CHECK(LiveAccounts::PlayerUuid("42") == LiveAccounts::PlayerUuid(QString::number(42)));
    CHECK(LiveAccounts::PlayerUuid("42") != LiveAccounts::PlayerUuid("43"));
    const QString accountsFile = folder.filePath("accounts.ini");
    bool protectedSessions = false;
    {
        QSettings settings(accountsFile, QSettings::IniFormat);
        settings.setValue("42/name", "AccountOne"); settings.setValue("43/name", "AccountTwo");
#ifdef Q_OS_WIN
        for (const QString& id : {QString("42"), QString("43")}) {
            QByteArray token = ("private-session-" + id).toUtf8();
            DATA_BLOB in{DWORD(token.size()), reinterpret_cast<BYTE*>(token.data())}, out{};
            if (!CryptProtectData(&in, L"test", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
                std::printf("SKIP: protected session restart; Windows DPAPI unavailable (error %lu)\n", GetLastError());
                protectedSessions = false;
                break;
            }
            protectedSessions = true;
            settings.setValue(id + "/session", QByteArray(reinterpret_cast<char*>(out.pbData), int(out.cbData)).toBase64());
            LocalFree(out.pbData);
        }
#endif
#ifdef Q_OS_MACOS
        for (const QString& id : {QString("42"), QString("43")}) {
            const QString key = "test-profile-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
            QByteArray token = ("private-session-" + id).toUtf8();
            CHECK(MacKeychain("store", key, token));
            settings.setValue(id + "/keyring", key);
        }
        protectedSessions = true;
#endif
        settings.sync();
    }
    LiveAccounts accounts(accountsFile);
    CHECK(accounts.Records().size() == 2);
    CHECK(!accounts.Find("42")->ready); // Restored secrets must be verified by the service.
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    if (protectedSessions) {
    CHECK(accounts.Find("42")->token == "private-session-42");
    CHECK(accounts.Find("43")->token == "private-session-43");
    LiveAccounts restarted(accountsFile);
    CHECK(restarted.Find("43")->token == accounts.Find("43")->token);
    QFile stored(accountsFile); CHECK(stored.open(QIODevice::ReadOnly));
    CHECK(!stored.readAll().contains("private-session"));
    accounts.Expire("42");
    CHECK(accounts.Find("42")->token.isEmpty());
    CHECK(accounts.Find("43")->token == "private-session-43");
    LiveAccounts afterExpiry(accountsFile);
    CHECK(afterExpiry.Find("42")->token.isEmpty() && afterExpiry.Find("43")->token == "private-session-43");
    accounts.Expire("43");
    }
#endif
    QFile json(file); CHECK(json.open(QIODevice::ReadOnly)); CHECK(!json.readAll().contains("session"));
    // Use public metadata only in the rendered settings.
    QSettings metadata(folder.filePath("launcher_accounts.ini"), QSettings::IniFormat);
    metadata.setValue("42/name", "AccountOne"); metadata.setValue("43/name", "AccountTwo"); metadata.sync();
    ProfileStore shown(file); CHECK(shown.Load(&error));
    Profile selected = *shown.Selected(); selected.live = true; selected.accountId = "42";
    ProfileDialog dialog(shown, selected, false);
    dialog.show(); app.processEvents();
    if (argc > 1) {
        QDir().mkpath(QString::fromLocal8Bit(argv[1]));
        CHECK(dialog.grab().save(QString::fromLocal8Bit(argv[1]) + "/profile-accounts.png"));
    }
    std::puts("PASS: legacy IDs, offline identity across mode changes, account metadata separation and editor render");
    if (protectedSessions) std::puts("PASS: protected session restart and independent expiry");
    return 0;
}
