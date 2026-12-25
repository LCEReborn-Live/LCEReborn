#include "../../launcher/Profiles.hpp"
#include "../../launcher/ProfileDialog.hpp"
#include "../../launcher/Theme.hpp"
#include <QFontDatabase>
#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QDir>
#include <cstdio>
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
    CHECK(original.id == "old" && !original.online && original.uuid == "0123456789abcdef0123456789abcdef");
    Profile online = original; online.online = true; online.accountId = "42";
    store.Put(online); CHECK(store.Save(&error)); CHECK(store.Load(&error));
    CHECK(store.Selected()->uuid == original.uuid && store.Selected()->accountId == "42");
    online = *store.Selected(); online.online = false; store.Put(online);
    CHECK(store.Save(&error)); CHECK(store.Load(&error));
    CHECK(store.Selected()->uuid == original.uuid && store.Selected()->id == original.id);
    const QString url = "http://127.0.0.1:9";
    const QString accountsFile = folder.filePath("saves/connect.dat");
    CHECK(QDir().mkpath(folder.filePath("saves")));
    bool protectedSessions = false;
#ifdef Q_OS_WIN
    {
        QByteArray saved = QByteArray(R"({"url":"http://127.0.0.1:9","token":"private-session-42","onlineId":"AccountOne",)")
            + R"("accounts":[{"token":"private-session-42","onlineId":"AccountOne","xuid":"42"},)"
            + R"({"token":"private-session-43","onlineId":"AccountTwo","xuid":"43"}]})";
        DATA_BLOB in{DWORD(saved.size()), reinterpret_cast<BYTE*>(saved.data())}, out{};
        if (CryptProtectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
            QFile sealed(accountsFile);
            CHECK(sealed.open(QIODevice::WriteOnly));
            CHECK(sealed.write(reinterpret_cast<char*>(out.pbData), out.cbData) == qint64(out.cbData));
            LocalFree(out.pbData);
            protectedSessions = true;
        } else
            std::printf("SKIP: saved accounts; Windows DPAPI unavailable (error %lu)\n", GetLastError());
    }
    if (protectedSessions) {
        CHECK(NetworkAccounts("http://127.0.0.1:10", accountsFile).Records().isEmpty());
        NetworkAccounts accounts(url, accountsFile);
        CHECK(accounts.Records().size() == 2 && accounts.CurrentId() == "42");
        CHECK(accounts.Find("43")->name == "AccountTwo");
        CHECK(accounts.Use("43") && accounts.CurrentId() == "43");
        CHECK(!accounts.Use("44") && accounts.CurrentId() == "43");
        NetworkAccounts restarted(url, accountsFile);
        CHECK(restarted.CurrentId() == "43" && restarted.Find("42")->token == "private-session-42");
        CHECK(accounts.Use(QString()) && accounts.CurrentId().isEmpty() && accounts.Records().size() == 2);
        CHECK(accounts.Use("43"));
        QFile stored(accountsFile); CHECK(stored.open(QIODevice::ReadOnly));
        CHECK(!stored.readAll().contains("private-session"));
        stored.close();
        accounts.SetLocked(true);
        accounts.Expire("private-session-42");
        CHECK(accounts.Find("42") != nullptr && !accounts.Use("42"));
        accounts.SetLocked(false);
        accounts.Expire("private-session-42");
        NetworkAccounts afterExpiry(url, accountsFile);
        CHECK(afterExpiry.Find("42") == nullptr && afterExpiry.CurrentId() == "43");
        accounts.Expire("private-session-43");
        CHECK(accounts.Records().isEmpty() && !QFile::exists(accountsFile));
    }
#endif
    QFile json(file); CHECK(json.open(QIODevice::ReadOnly)); CHECK(!json.readAll().contains("session"));
    ProfileStore shown(file); CHECK(shown.Load(&error));
    Profile selected = *shown.Selected(); selected.online = true; selected.accountId = "42";
    ProfileDialog dialog(shown, selected, false);
    dialog.show(); app.processEvents();
    if (argc > 1) {
        QDir().mkpath(QString::fromLocal8Bit(argv[1]));
        CHECK(dialog.grab().save(QString::fromLocal8Bit(argv[1]) + "/profile-accounts.png"));
    }
    std::puts("PASS: legacy IDs, offline identity across mode changes, account separation and editor render");
    if (protectedSessions) std::puts("PASS: shared sign-in file, account switching, locking and expiry");
    return 0;
}
