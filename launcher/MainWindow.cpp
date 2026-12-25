#include "MainWindow.hpp"

#include <QApplication>
#include <QCoreApplication>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QSaveFile>
#include <QFrame>
#include <QDateTime>
#include <QGuiApplication>
#include <QScreen>
#include <QPropertyAnimation>
#include <QEasingCurve>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QInputDialog>
#include <QImage>
#include <QMessageBox>
#include <QMenu>
#include <QSystemTrayIcon>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QProcess>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <memory>
#include <stdexcept>
#include <string>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <mmsystem.h>
#endif

#include "BuildVersion.hpp"
#include "GameArt.hpp"
#include "GameRunner.hpp"
#include "LauncherFrame.hpp"
#include "LauncherPaths.hpp"
#include "NewsTab.hpp"
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
#include "PartialUpdateDownload.hpp"
#include <QLocale>
#include <QThread>
#include <memory>
#endif
#include "ProfileDialog.hpp"
#include "ProfilePopup.hpp"
#include "Profiles.hpp"
#include "ProfilesTab.hpp"
#include "SetupPage.hpp"
#include "Skins.hpp"
#include "Widgets.hpp"

namespace
{
#ifdef Q_OS_WIN
unsigned int gNoticeSoundGeneration = 0;
#endif

void PlayNoticeSound(QObject* context)
{
#ifdef Q_OS_WIN
    const unsigned int generation = ++gNoticeSoundGeneration;
    mciSendStringW(L"close LCEInviteSound", nullptr, 0, nullptr);
    const QString soundPath = QDir::toNativeSeparators(
        QDir(QCoreApplication::applicationDirPath()).filePath("resources/xbox-360-achievement-sound.mp3"));
    const QString open = QString("open \"%1\" type mpegvideo alias LCEInviteSound").arg(soundPath);
    if (mciSendStringW(reinterpret_cast<LPCWSTR>(open.utf16()), nullptr, 0, nullptr) == 0
        && mciSendStringW(L"play LCEInviteSound", nullptr, 0, nullptr) == 0)
    {
        QTimer::singleShot(10000, context, [generation] {
            if (generation == gNoticeSoundGeneration)
            {
                mciSendStringW(L"stop LCEInviteSound", nullptr, 0, nullptr);
                mciSendStringW(L"close LCEInviteSound", nullptr, 0, nullptr);
            }
        });
        return;
    }
    mciSendStringW(L"close LCEInviteSound", nullptr, 0, nullptr);
#else
    Q_UNUSED(context);
#endif
    QApplication::beep();
}
}

namespace
{
enum Page
{
    NewsPage,
    LogPage,
    ProfilesPage,
    PageCount
};

const char* const kPageNames[PageCount] = {"News", "Game Log", "Profiles"};
const int kBottomRowHeight = 62;

}

MainWindow::MainWindow(ProfileStore& store, QWidget* parent)
    : QMainWindow(parent), mStore(store), mRunner(new GameRunner(this)),
      mNetworkButton(new GameButton("LCE Network", this)), mPanorama(new Panorama(this)),
      mRoot(new QStackedWidget(mPanorama)), mShellLayout(nullptr), mTabs(new TabbedPanel(this)),
      mPages(new QStackedWidget(this)), mSetup(new SetupPage(this)), mNews(new NewsTab(this)),
      mLog(new GameLogTab(this)), mProfileButton(new GameButton(QString(), this)), mPlay(new PlayButton(this)),
      mStatus(new ShadowLabel(QString(), 16, this))
{
    setWindowTitle(QString("LCEReborn Launcher - %1").arg(BuildVersion()));
    resize(1280, 720);
    setMinimumSize(960, 600);

    mPages->addWidget(mNews);
    mPages->addWidget(mLog);
    auto* profiles = new ProfilesTab(mStore, this);
    mPages->addWidget(profiles);
    for (const char* name : kPageNames)
        mTabs->AddTab(name);
    mTabs->SetContent(mPages);
    connect(mTabs, &TabbedPanel::CurrentChanged, mPages, &QStackedWidget::setCurrentIndex);

    auto* corner = new QWidget(this);
    auto* cornerLayout = new QHBoxLayout(corner);
    cornerLayout->setContentsMargins(0, 0, 0, 0);
    cornerLayout->setSpacing(12);
    auto* mark = new QLabel(corner);
    mark->setPixmap(QPixmap(":/launcher/mark.png").scaled(32, 32, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    mark->setFixedSize(32, 32);
    cornerLayout->addStretch(1);
    mNetworkButton->SetPixelSize(14);
    mNetworkButton->SetReadableFont(true);
    mNetworkButton->setFixedSize(150, 40);
    cornerLayout->addWidget(mNetworkButton);
    cornerLayout->addWidget(mark);
    cornerLayout->addWidget(new ShadowLabel("LCE Reborn", 24, corner));
    mTabs->SetCorner(corner);

    mProfileButton->SetPixelSize(20);
    mProfileButton->setFixedSize(360, kBottomRowHeight);
    mPlay->setFixedSize(280, kBottomRowHeight);
    auto* update = new GameButton("Update", this);
    mUpdateButton = update;
    update->SetPixelSize(20);
    update->setFixedSize(150, kBottomRowHeight);
    update->hide();
    auto* build = new ShadowLabel(QString("Build %1").arg(BuildVersion()), 16, this);
    auto* statusColumn = new QVBoxLayout;
    statusColumn->setSpacing(6);
    statusColumn->addStretch(1);
    statusColumn->addWidget(mStatus);
    statusColumn->addWidget(build);
    statusColumn->addStretch(1);

    auto* bottomRow = new QHBoxLayout;
    bottomRow->setSpacing(20);
    bottomRow->addWidget(mProfileButton);
    bottomRow->addLayout(statusColumn, 1);
    bottomRow->addWidget(update);
    bottomRow->addWidget(mPlay);

    auto* shell = new QWidget(this);
    mShellLayout = new QVBoxLayout(shell);
    mShellLayout->setSpacing(12);
    mShellLayout->addWidget(mTabs, 1);
    mShellLayout->addLayout(bottomRow);

    mRoot->addWidget(mSetup);
    mRoot->addWidget(shell);
    auto* rootLayout = new QVBoxLayout(mPanorama);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->addWidget(mRoot);
    InstallLauncherFrame(*this, mPanorama);

    if (QSystemTrayIcon::isSystemTrayAvailable())
    {
        mTrayIcon = new QSystemTrayIcon(QApplication::windowIcon(), this);
        mTrayIcon->setToolTip("LCEReborn");
        QMenu* trayMenu = new QMenu(this);
        QAction* open = trayMenu->addAction("Open LCEReborn");
        QAction* quit = trayMenu->addAction("Exit LCEReborn");
        connect(open, &QAction::triggered, this, [this] { showNormal(); raise(); activateWindow(); });
        connect(quit, &QAction::triggered, this, [this] {
            mQuitRequested = true;
            const bool accepted = close();
            mQuitRequested = false;
            // Closing an already hidden window does not emit lastWindowClosed.
            // Quit explicitly, but only after closeEvent's confirmations pass.
            if (accepted) QApplication::quit();
        });
        connect(mTrayIcon, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
            { showNormal(); raise(); activateWindow(); }
        });
        mTrayIcon->setContextMenu(trayMenu);
        mTrayIcon->show();
    }

    connect(&mStore, &ProfileStore::Changed, this, &MainWindow::RefreshProfiles);
    connect(mProfileButton, &GameButton::clicked, this, &MainWindow::ShowProfileMenu);
    connect(mPlay, &PlayButton::clicked, this, &MainWindow::Play);
    connect(mNetworkButton, &GameButton::clicked, this, &MainWindow::OpenAccount);
    QTimer* accountWatch = new QTimer(this);
    accountWatch->setInterval(1000);
    connect(accountWatch, &QTimer::timeout, this, [this] {
        if (mStore.Accounts().ReloadIfChanged())
            AdoptGameAccount();
    });
    accountWatch->start();
    QTimer* inbox = new QTimer(this);
    inbox->setInterval(10000);
    connect(inbox, &QTimer::timeout, this, &MainWindow::PollInbox);
    inbox->start();
    QTimer* accountRefresh = new QTimer(this);
    accountRefresh->setInterval(5 * 60 * 1000);
    connect(accountRefresh, &QTimer::timeout, this, [this] { mStore.Accounts().Refresh(); });
    accountRefresh->start();
    connect(mRunner, &GameRunner::Output, mLog, &GameLogTab::Add);
    connect(mRunner, &GameRunner::Started, this, &MainWindow::OnGameStarted);
    connect(mRunner, &GameRunner::Finished, this, &MainWindow::OnGameFinished);
    connect(mSetup, &SetupPage::Message, mLog, &GameLogTab::AddLauncherMessage);
    connect(mSetup, &SetupPage::Imported, this, &MainWindow::OnImported);
    connect(mSetup, &SetupPage::BackRequested, this, [this] { mRoot->setCurrentIndex(1); });
    connect(mNews, &NewsTab::UpdateChecked, this,
            [this, update](const QString& newerName, const QString& installerUrl, const QString& releaseUrl) {
        mUpdateName = newerName;
        mUpdateInstallerUrl = installerUrl;
        mUpdateReleaseUrl = releaseUrl;
        update->setVisible(!newerName.isEmpty());
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
        update->setEnabled(!releaseUrl.isEmpty() && !mPartialUpdateBusy);
        update->setToolTip(QString("Check available updates for %1.").arg(newerName));
#else
        update->setEnabled(!installerUrl.isEmpty() || !releaseUrl.isEmpty());
        update->setToolTip(installerUrl.isEmpty() ? QString("%1 is available; its installer is not published yet.").arg(newerName)
                                                   : QString("Download and install %1.").arg(newerName));
#endif
    });
    connect(update, &GameButton::clicked, this, &MainWindow::DownloadLauncherUpdate);
    connect(profiles, &ProfilesTab::ReimportRequested, this, [this] {
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
        if (mPartialUpdateBusy)
            return;
#endif
        if (mRunner->IsRunning())
        {
            QMessageBox::information(this, "Re-import Game Files", "Close the game before importing its files again.");
            return;
        }
        mSetup->SetCanGoBack(true);
        mRoot->setCurrentIndex(0);
    });
    QSettings settings(LauncherPaths::SettingsFile(), QSettings::IniFormat);
    restoreGeometry(settings.value("window/geometry").toByteArray());
    const int page = settings.value("window/page", NewsPage).toInt();
    ShowPage(page >= 0 && page < PageCount ? page : NewsPage);
    const bool imported = QFileInfo(LauncherPaths::ContentCheckFile()).isFile();
    mRoot->setCurrentIndex(imported ? 1 : 0);
    if (imported && !settings.value("notices/packsFolder", false).toBool())
        QTimer::singleShot(0, this, &MainWindow::ShowPacksNotice);

    connect(&mStore.Accounts(), &NetworkAccounts::Changed, this, &MainWindow::RefreshProfiles);
    if (mStore.Accounts().CurrentId().isEmpty())
        RefreshProfiles();
    else
        AdoptGameAccount();
    mStore.Accounts().Refresh();
}

void MainWindow::DownloadLauncherUpdate()
{
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    if (mUpdateName.isEmpty() || mPartialUpdateBusy)
        return;
    if (mRunner->IsRunning() || mSetup->IsBusy())
    {
        QMessageBox::information(this, "Update LCEReborn", "Close the game or finish setup before updating.");
        return;
    }
    const QString root = QFileInfo(LauncherPaths::InstallDir()).canonicalFilePath();
    const QUrl releasePage(mUpdateReleaseUrl);
    const auto fullUpdate = [this, root, releasePage](const QString& reason) {
        DownloadFullUpdate(root, releasePage, reason);
    };

    mPartialUpdateBusy = true;
    if (mUpdateButton) mUpdateButton->setEnabled(false);
    SetStatus("Checking installed files and available update packages...", GameColours::kWarning);
    struct Result
    {
        PartialUpdate::Offer offer;
#ifdef Q_OS_LINUX
        PartialUpdate::ImageOffer image;
#endif
        QString error;
        QString package;
    };
    const auto result = std::make_shared<Result>();
    auto* check = QThread::create([root, releasePage, result] {
        try
        {
#ifdef Q_OS_LINUX
            if (LauncherPaths::RunsFromAppImage())
                result->image = PartialUpdate::FindImageOffer(qEnvironmentVariable("APPIMAGE"), releasePage);
            else
#endif
                result->offer = PartialUpdate::FindOffer(root, releasePage);
        }
        catch (const std::exception& error) { result->error = QString::fromUtf8(error.what()); }
    });
    connect(check, &QThread::finished, this, [this, check, root, result, fullUpdate] {
        check->deleteLater();
        if (!result->error.isEmpty())
        {
            fullUpdate(result->error);
            return;
        }
        const auto& offer = result->offer;
#ifdef Q_OS_LINUX
        const bool appImage = !result->image.path.isEmpty();
        const auto bytes = appImage ? result->image.bytes : offer.bytes;
        const QString version = appImage ? result->image.version : offer.version;
        const QString action = "Reopen the launcher after updating.";
#else
        const auto bytes = offer.bytes;
        const QString version = offer.version;
        const QString action = "The launcher will close and reopen after updating.";
#endif
        const QString size = QLocale().formattedDataSize(bytes);
        QMessageBox confirm(QMessageBox::Question, "Update LCEReborn",
            QString("Download %1 (%2, %3 bytes)? %4").arg(version, size, QLocale().toString(bytes), action),
            QMessageBox::Yes | QMessageBox::No, this);
        confirm.setDefaultButton(QMessageBox::No);
        QStringList details;
        for (const auto& file : offer.plan.add) details.append("+ " + file);
        for (const auto& file : offer.plan.replace) details.append("~ " + file);
        for (const auto& file : offer.plan.remove) details.append("- " + file);
        if (!details.isEmpty())
            confirm.setDetailedText(details.join('\n'));
        if (confirm.exec() != QMessageBox::Yes)
        {
            mPartialUpdateBusy = false;
            if (mUpdateButton) mUpdateButton->setEnabled(true);
            SetStatus("Update canceled", GameColours::kWarning);
            return;
        }
        SetStatus("Downloading update (" + size + ")...", GameColours::kWarning);
        auto* download = QThread::create([result, root] {
            try
            {
#ifdef Q_OS_LINUX
                if (!result->image.path.isEmpty())
                {
                    PartialUpdate::ApplyImage(result->image);
                    return;
                }
#endif
                result->package = PartialUpdate::DownloadPackage(result->offer);
#ifdef Q_OS_LINUX
                PartialUpdate::Apply(root, result->package, result->offer.packageHash,
                                     result->offer.baseId, result->offer.targetId);
#endif
            }
            catch (const std::exception& error) { result->error = QString::fromUtf8(error.what()); }
        });
        connect(download, &QThread::finished, this, [this, download, root, result, fullUpdate] {
            download->deleteLater();
            if (!result->error.isEmpty())
            {
                if (!result->package.isEmpty()) QFile::remove(result->package);
                fullUpdate(result->error);
                return;
            }
#ifdef Q_OS_WIN
            mPartialUpdateBusy = false;
            if (mUpdateButton) mUpdateButton->setEnabled(true);
            const auto& offer = result->offer;
            if (result->error.isEmpty())
            {
                if (mRunner->IsRunning() || mSetup->IsBusy())
                    result->error = "Close the game and finish setup before updating.";
                else if (!PartialUpdate::StartHelper(root, {"--partial", root, QString::number(GetCurrentProcessId()),
                                                           QString::fromLatin1(offer.packageHash),
                                                           QString::fromLatin1(offer.baseId),
                                                           QString::fromLatin1(offer.targetId)}, result->package))
                    result->error = "Could not start the update helper from this installation.";
            }
            if (!result->error.isEmpty())
            {
                if (!result->package.isEmpty()) QFile::remove(result->package);
                SetStatus("Update failed", GameColours::kWarning);
                QMessageBox::warning(this, "Update LCEReborn", result->error);
                return;
            }
#else
            if (!result->package.isEmpty()) QFile::remove(result->package);
            QMessageBox::information(this, "Update LCEReborn", "Update installed. Reopen the launcher.");
            mPartialUpdateBusy = false;
#endif
            mQuitRequested = true;
            QApplication::quit();
        });
        download->start();
    });
    check->start();
#endif
}

#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
void MainWindow::DownloadFullUpdate(const QString& root, const QUrl& releasePage, const QString& reason)
{
    using PartialUpdate::FullPackage;
    FullPackage kind = FullPackage::Portable;
#ifdef Q_OS_WIN
    if (!root.isEmpty() && !PartialUpdate::InstalledRegistryKey(root).isEmpty())
        kind = FullPackage::Installer;
#else
    if (LauncherPaths::RunsFromAppImage())
        kind = FullPackage::AppImage;
#endif
    mLog->AddLauncherMessage(LogLevel::Info, "Downloading the full update. Partial update unavailable: " + reason);
    SetStatus("Downloading the full update...", GameColours::kWarning);
    struct Result
    {
        PartialUpdate::FullOffer offer;
        QString package;
        QString error;
    };
    const auto result = std::make_shared<Result>();
    auto* download = QThread::create([root, releasePage, kind, result] {
        try
        {
            if (root.isEmpty())
                throw std::runtime_error("The installation folder is unavailable.");
            PartialUpdate::VerifyProcessesClosed(root);
            result->offer = PartialUpdate::FindFullOffer(releasePage, kind);
#ifdef Q_OS_LINUX
            if (kind == FullPackage::AppImage)
            {
                PartialUpdate::ApplyFullImage(qEnvironmentVariable("APPIMAGE"), result->offer);
                return;
            }
#endif
            result->package = PartialUpdate::DownloadFullPackage(result->offer, kind);
#ifdef Q_OS_LINUX
            PartialUpdate::ApplyPortable(root, result->package, result->offer.digest, result->offer.version);
#endif
        }
        catch (const std::exception& error) { result->error = QString::fromUtf8(error.what()); }
    });
    connect(download, &QThread::finished, this, [this, download, root, kind, result] {
        download->deleteLater();
        mPartialUpdateBusy = false;
        if (mUpdateButton) mUpdateButton->setEnabled(true);
#ifdef Q_OS_WIN
        if (result->error.isEmpty())
        {
            const QString pid = QString::number(GetCurrentProcessId());
            QStringList args;
            if (kind == FullPackage::Installer)
            {
                args = {QDir::toNativeSeparators(result->package),
                        QDir::toNativeSeparators(QCoreApplication::applicationFilePath()), pid};
            }
            else
            {
                args = {"--portable", root, pid, QString::fromLatin1(result->offer.digest), result->offer.version,
                        result->package};
            }
            try
            {
                PartialUpdate::VerifyProcessesClosed(root);
                if (!PartialUpdate::StartHelper(root, args))
                    throw std::runtime_error("Could not start the update helper from this installation.");
            }
            catch (const std::exception& error) { result->error = QString::fromUtf8(error.what()); }
        }
        if (!result->error.isEmpty() && !result->package.isEmpty())
            QFile::remove(result->package);
#else
        if (!result->package.isEmpty()) QFile::remove(result->package);
#endif
        if (!result->error.isEmpty())
        {
            SetStatus("Full update failed", GameColours::kWarning);
            QMessageBox::warning(this, "Update LCEReborn", result->error);
            return;
        }
#ifdef Q_OS_LINUX
        QMessageBox::information(this, "Update LCEReborn", "Update installed. Reopen the launcher.");
#endif
        mQuitRequested = true;
        QApplication::quit();
    });
    download->start();
}
#endif

void MainWindow::ShowPage(int index)
{
    mTabs->SetCurrent(index);
    mPages->setCurrentIndex(index);
}

void MainWindow::OpenAccount()
{
    if (const Profile* profile = mStore.Selected())
        ProfileDialog::Run(this, mStore, *profile, false);
}

void MainWindow::AdoptGameAccount()
{
    const Profile* found = mStore.Find(mGameProfileId);
    if (found == nullptr)
        found = mStore.Selected();
    if (found == nullptr)
        return;
    Profile profile = *found;
    const QString current = mStore.Accounts().CurrentId();
    if (profile.online != !current.isEmpty() || (profile.online && profile.accountId != current))
    {
        profile.online = !current.isEmpty();
        profile.accountId = current;
        mStore.Put(profile);
        SaveProfiles();
    }
    RefreshProfiles();
}

void MainWindow::PollInbox()
{
    if (mRunner->IsRunning() || mAccountToken.isEmpty() || mInboxPending || !mInboxAvailable)
        return;
    mInboxPending = true;
    const QString token = mAccountToken;
    QNetworkReply* reply = mStore.Accounts().Post("inbox", token);
    connect(reply, &QNetworkReply::finished, this, [this, reply, token] {
        mInboxPending = false;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QJsonObject inbox = QJsonDocument::fromJson(reply->readAll()).object();
        reply->deleteLater();
        if (token != mAccountToken)
            return;
        if (status == 401)
            mStore.Accounts().Expire(token);
        else if (status == 403 || status == 404)
        {
            mInboxAvailable = false;
            mLog->AddLauncherMessage(LogLevel::Info,
                                     "This LCE Network server can't send invites to the launcher. They still arrive in the game.");
        }
        else if (status == 200)
            ReadInbox(inbox);
    });
}

void MainWindow::ReadInbox(const QJsonObject& inbox)
{
    if (mRunner->IsRunning())
        return;
    const QJsonArray invites = inbox.value("invites").toArray();
    const QJsonArray requests = inbox.value("requests").toArray();
    QSet<QString> waiting;
    for (const QJsonValue& value : requests)
        waiting.insert(value.toObject().value("onlineId").toString());
    mSeenFriendRequests.intersect(waiting);
    if (mNotice)
        return;
    for (const QJsonValue& value : invites)
    {
        const QJsonObject invite = value.toObject();
        const QString id = invite.value("id").toString();
        const QString from = invite.value("from").toString();
        const QString session = invite.value("sessionId").toString();
        if (id.isEmpty() || from.isEmpty() || session.isEmpty() || mSeenInvites.contains(id))
            continue;
        mSeenInvites.insert(id);
        ShowNotice(from, invite.value("avatar").toString(), invite.value("title").toString(), id, session);
        return;
    }
    for (const QJsonValue& value : requests)
    {
        const QJsonObject request = value.toObject();
        const QString from = request.value("onlineId").toString();
        if (from.isEmpty() || mSeenFriendRequests.contains(from))
            continue;
        mSeenFriendRequests.insert(from);
        ShowNotice(from, request.value("avatar").toString(), QString(), QString(), QString());
        return;
    }
}

void MainWindow::ShowNotice(const QString& onlineId, const QString& avatarPath, const QString& world,
                            const QString& inviteId, const QString& sessionId)
{
    const bool friendRequest = inviteId.isEmpty();
    const QString token = mAccountToken;
    QWidget* toast = new QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    toast->setAttribute(Qt::WA_DeleteOnClose);
    toast->setAttribute(Qt::WA_ShowWithoutActivating);
    toast->setAttribute(Qt::WA_TranslucentBackground);
    auto* panel = new QFrame(toast);
    panel->setObjectName("noticeToast");
    auto* outer = new QVBoxLayout(toast);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(panel);
    toast->setFixedWidth(380);
    toast->setStyleSheet("QFrame#noticeToast { background:#36342f; border:2px solid #171614; border-radius:12px; }"
                         "QLabel { color:#e7e3d8; border:0; background:transparent; }"
                         "QLabel#noticeAvatar { background:#5a564e; border:2px solid #171614; border-radius:8px; "
                         "color:#f2e5c4; font-weight:bold; }");
    QVBoxLayout* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(12);
    toast->setFont(QFont("Segoe UI", 10));
    auto* header = new QHBoxLayout;
    header->setSpacing(12);
    auto* avatar = new QLabel(onlineId.left(1).toUpper(), toast);
    avatar->setObjectName("noticeAvatar");
    avatar->setAlignment(Qt::AlignCenter);
    avatar->setFixedSize(48, 48);
    QPointer<QLabel> safeAvatar(avatar);
    mStore.Accounts().LoadAvatar(avatarPath, [safeAvatar](const QPixmap& image) {
        if (safeAvatar)
            safeAvatar->setPixmap(image.scaled(44, 44, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    });
    auto* message = new QVBoxLayout;
    message->setSpacing(4);
    QLabel* title = new QLabel(friendRequest ? "Friend Request" : "Game Invite", toast);
    title->setStyleSheet("font-weight:bold; font-size:16px; color:#f2e5c4; border:0;");
    QLabel* detail = new QLabel(friendRequest ? QString("%1 wants to be your friend").arg(onlineId)
                                              : QString("%1 invited you to %2")
                                                    .arg(onlineId, world.isEmpty() ? QString("their world") : world),
                                toast);
    detail->setTextFormat(Qt::PlainText);
    detail->setWordWrap(true);
    message->addWidget(title);
    message->addWidget(detail);
    header->addWidget(avatar, 0, Qt::AlignTop);
    header->addLayout(message, 1);
    QHBoxLayout* actions = new QHBoxLayout;
    GameButton* accept = new GameButton("Accept", toast);
    GameButton* decline = new GameButton("Decline", toast);
    for (GameButton* button : {accept, decline})
    {
        button->SetPixelSize(15);
        button->SetReadableFont(false);
        button->setFixedHeight(36);
        actions->addWidget(button);
    }
    accept->SetPrimary(true);
    layout->addLayout(header);
    layout->addLayout(actions);

    QPointer<QWidget> safeToast(toast);
    QPointer<QLabel> safeDetail(detail);
    QPointer<GameButton> safeAccept(accept);
    QPointer<GameButton> safeDecline(decline);
    const auto answer = [this, token, onlineId, inviteId, friendRequest, safeToast, safeDetail, safeAccept,
                         safeDecline](bool allow) {
        if (token != mAccountToken)
        {
            if (safeToast)
                safeToast->close();
            return;
        }
        if (safeAccept)
            safeAccept->setEnabled(false);
        if (safeDecline)
            safeDecline->setEnabled(false);
        QNetworkReply* reply = friendRequest
            ? mStore.Accounts().Post(allow ? "friends/accept" : "friends/decline", token,
                                     QJsonObject{{"onlineId", onlineId}})
            : mStore.Accounts().Post("invites/" + inviteId + "/decline", token);
        connect(reply, &QNetworkReply::finished, this, [this, reply, token, safeToast, safeDetail, safeAccept,
                                                       safeDecline] {
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            reply->deleteLater();
            if (status == 0 || status == 429 || status >= 500)
            {
                if (safeDetail)
                    safeDetail->setText("LCE Network didn't answer. Try again.");
                if (safeAccept)
                    safeAccept->setEnabled(true);
                if (safeDecline)
                    safeDecline->setEnabled(true);
                return;
            }
            if (safeToast)
                safeToast->close();
            if (token == mAccountToken)
                QTimer::singleShot(0, this, &MainWindow::PollInbox);
        });
    };
    if (friendRequest)
        connect(accept, &GameButton::clicked, this, [answer] { answer(true); });
    else
        connect(accept, &GameButton::clicked, this, [this, toast, sessionId] {
            toast->close();
            AcceptInvite(sessionId);
        });
    connect(decline, &GameButton::clicked, this, [answer] { answer(false); });

    mNotice = toast;
    toast->adjustSize();
    QPoint destination = toast->pos();
    if (QScreen* screen = QGuiApplication::primaryScreen())
    {
        const QRect available = screen->availableGeometry();
        destination = QPoint(available.right() - toast->width() - 16, available.bottom() - toast->height() - 16);
        toast->move(available.right() + 4, destination.y());
    }
    PlayNoticeSound(this);
    toast->show();
    toast->raise();
    QPropertyAnimation* animation = new QPropertyAnimation(toast, "pos", toast);
    animation->setDuration(400);
    animation->setEasingCurve(QEasingCurve::OutCubic);
    animation->setStartValue(toast->pos());
    animation->setEndValue(destination);
    animation->start(QAbstractAnimation::DeleteWhenStopped);
}

void MainWindow::AcceptInvite(const QString& sessionId)
{
    if (mAccountToken.isEmpty() || mRunner->IsRunning())
        return;
    const QString problem = GameRunner::CheckGameReady();
    if (!problem.isEmpty())
    {
        QMessageBox::information(this, "LCE Network", problem);
        return;
    }
    mPendingInvite = sessionId;
    Play();
}

void MainWindow::resizeEvent(QResizeEvent* event)
{
    QMainWindow::resizeEvent(event);
    if (mShellLayout == nullptr)
        return;
    const int sides = qMax(16, width() * 60 / 1280);
    mShellLayout->setContentsMargins(sides, qMax(12, height() * 22 / 720), sides, qMax(12, height() * 16 / 720));
}

void MainWindow::ShowProfileMenu()
{
    auto* popup = new ProfilePopup(mStore, this);
    connect(popup, &ProfilePopup::ProfileChosen, this, [this](const QString& id) {
        mStore.Select(id);
        SaveProfiles();
    });
    connect(popup, &ProfilePopup::NewRequested, this,
            [this] { ProfileDialog::Run(this, mStore, mStore.MakeNew(ProfileStore::DefaultUsername()), true); });
    connect(popup, &ProfilePopup::EditRequested, this, [this] {
        if (const Profile* profile = mStore.Selected())
            ProfileDialog::Run(this, mStore, *profile, false);
    });
    connect(popup, &ProfilePopup::ManageRequested, this, [this] { ShowPage(ProfilesPage); });
    popup->ShowAbove(mProfileButton);
}

void MainWindow::RefreshProfiles()
{
    if (const Profile* profile = mStore.Selected())
    {
        const auto* account = profile->online ? mStore.Accounts().Find(profile->accountId) : nullptr;
        if (!mRunner->IsRunning())
        {
            mStore.Accounts().Use(account ? account->id : QString());
            const QString token = account ? account->token : QString();
            mAccountName = account ? account->name : QString();
            if (token != mAccountToken)
            {
                mAccountToken = token;
                mSeenInvites.clear();
                mSeenFriendRequests.clear();
                if (mNotice)
                    mNotice->close();
                QTimer::singleShot(0, this, &MainWindow::PollInbox);
            }
        }
        mProfileButton->setText(account ? account->name : profile->username);
        mProfileButton->SetSubtitle(QString());
        mProfileButton->SetIcon(Skins::FaceFor(*profile, kSlotIconSize), true);
        mProfileButton->setToolTip(QString("Playing as %1 with the profile %2").arg(account ? account->name : profile->username, profile->name));
        mLog->SetLogsFolder(ProfileStore::GameDirFor(*profile) + "/logs");
    }
    RefreshStatus();
}

void MainWindow::SetStatus(const QString& text, const QColor& colour)
{
    mStatus->SetText(text);
    mStatus->SetColour(colour);
    mStatus->setToolTip(text);
}

void MainWindow::RefreshStatus()
{
    const Profile* profile = mStore.Selected();
    const QString who = profile != nullptr ? QString("Play as %1").arg(mAccountName.isEmpty() ? profile->username : mAccountName) : QString();
    mTabs->SetMarked(LogPage, mRunner->IsRunning());
    if (mRunner->IsRunning())
    {
        mPlay->setEnabled(false);
        mPlay->SetLabels("Playing", "The game is running");
        SetStatus("The game is running. Its output is in the Game Log.", GameColours::kText);
        return;
    }
    const QString problem = GameRunner::CheckGameReady();
    if (!problem.isEmpty())
    {
        mPlay->setEnabled(false);
        mPlay->SetLabels("Play", problem);
        SetStatus(problem, GameColours::kWarning);
        return;
    }
    mPlay->setEnabled(true);
    mPlay->SetLabels("Play", who);
    SetStatus("Ready to play", GameColours::kReady);
}

void MainWindow::Play()
{
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    if (mPartialUpdateBusy)
        return;
#endif
    if (mRunner->IsRunning()) return;
    const Profile* selected = mStore.Selected();
    if (!selected) return;
    if (selected->online && mStore.Accounts().Find(selected->accountId) == nullptr)
    {
        mPendingInvite.clear();
        QMessageBox::information(this, "LCE Network",
                                 "This profile's account is signed out. Sign in again, or switch the profile to Offline.");
        OpenAccount();
        return;
    }
    StartGame();
}

void MainWindow::StartGame()
{
    const QString invite = mPendingInvite;
    mPendingInvite.clear();
    const QString problem = GameRunner::CheckGameReady();
    if (!problem.isEmpty())
    {
        mLog->AddLauncherMessage(LogLevel::Warn, problem);
        RefreshStatus();
        return;
    }
    const Profile* profile = mStore.Selected();
    if (profile == nullptr)
        return;

    if (!mStore.Accounts().Use(profile->online ? profile->accountId : QString()))
        mLog->AddLauncherMessage(LogLevel::Warn, "The LCE Network sign-in could not be passed to the game.");
    mGameProfileId = profile->id;
    mLog->AddLauncherMessage(LogLevel::Info, QString("Starting the game as %1 with the profile %2.")
                                                 .arg(mAccountName.isEmpty() ? profile->username : mAccountName,
                                                      profile->name));
    QString error;
    // An AppImage's files go away when the launcher exits, so there the launcher waits hidden for the game instead.
    if (profile->afterLaunch == AfterLaunch::Close && !LauncherPaths::RunsFromAppImage())
    {
        if (!mRunner->StartDetached(*profile, &error, invite))
        {
            mLog->AddLauncherMessage(LogLevel::Error, error);
            QMessageBox::warning(this, "Play", error);
            return;
        }
        mQuitRequested = true;
        const bool accepted = close();
        mQuitRequested = false;
        if (accepted)
            QApplication::quit();
        return;
    }
    ShowPage(LogPage);
    mStore.Accounts().SetLocked(true);
    if (!mRunner->Start(*profile, &error, invite))
    {
        mStore.Accounts().SetLocked(false);
        mLog->AddLauncherMessage(LogLevel::Error, error);
        QMessageBox::warning(this, "Play", error);
        RefreshStatus();
    }
}

void MainWindow::OnGameStarted()
{
    if (mNotice)
        mNotice->close();
    RefreshStatus();
    const Profile* profile = mStore.Selected();
    if (profile != nullptr && (profile->afterLaunch == AfterLaunch::Hide || profile->afterLaunch == AfterLaunch::Close))
    {
        mHiddenForGame = true;
        mCloseAfterGame = profile->afterLaunch == AfterLaunch::Close && !mTrayIcon;
        hide();
    }
}

void MainWindow::OnGameFinished(int exitCode, bool crashed)
{
    mStore.Accounts().SetLocked(false);
    if (mStore.Accounts().ReloadIfChanged())
        AdoptGameAccount();
    mGameProfileId.clear();
    RefreshProfiles();
    if (crashed || exitCode != 0)
    {
        QString code = QString::number(exitCode);
#ifdef Q_OS_WIN
        code += QString(" / 0x%1").arg(QString::number(static_cast<quint32>(exitCode), 16)
                                          .toUpper().rightJustified(8, QLatin1Char('0')));
#endif
        mLog->AddLauncherMessage(LogLevel::Error,
                                crashed ? QString("The game crashed (exit code %1).").arg(code)
                                        : QString("The game exited with code %1.").arg(code));
    }
    else
        mLog->AddLauncherMessage(LogLevel::Info, "The game closed.");
    if (mCloseAfterGame && !crashed && exitCode == 0)
    {
        QApplication::quit();
        return;
    }
    mCloseAfterGame = false;
    if (mHiddenForGame)
    {
        mHiddenForGame = false;
        show();
        raise();
        activateWindow();
    }
    if (crashed || exitCode != 0)
        ShowPage(LogPage);
    mStore.NotifySkinsChanged();
}

void MainWindow::OnImported()
{
    GameArt::Reload();
    QApplication::setFont(GameFont(16));
    for (QWidget* widget : QApplication::allWidgets())
    {
        QEvent fontChange(QEvent::ApplicationFontChange);
        QCoreApplication::sendEvent(widget, &fontChange);
        widget->updateGeometry();
    }
    mPanorama->Reload();
    mNews->Refresh();
    mStore.NotifySkinsChanged();
    mRoot->setCurrentIndex(1);
    QSettings(LauncherPaths::SettingsFile(), QSettings::IniFormat).setValue("notices/packsFolder", true);
    update();
}

void MainWindow::ShowPacksNotice()
{
    QSettings(LauncherPaths::SettingsFile(), QSettings::IniFormat).setValue("notices/packsFolder", true);
    QMessageBox notice(QMessageBox::Information, "Packs",
                       "DLC and skin packs in your imported game content load automatically. If a pack is not "
                       "included there, you can add it from the Packs folder.\n\n"
                       "Copy the pack folder from content/WiiU/DLC or content/WiiU/CU/DLC in your update 688 dump "
                       "into the packs folder, and it loads the next time you play.",
                       QMessageBox::NoButton, this);
    QPushButton* open = notice.addButton("Open Packs Folder", QMessageBox::ActionRole);
    notice.addButton(QMessageBox::Ok);
    notice.exec();
    const Profile* profile = mStore.Selected();
    if (notice.clickedButton() != open || profile == nullptr)
        return;
    const QString folder = ProfileStore::GameDirFor(*profile) + "/packs";
    QDir().mkpath(folder);
    QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

void MainWindow::SaveProfiles()
{
    QString error;
    if (!mStore.Save(&error))
        mLog->AddLauncherMessage(LogLevel::Error, error);
}

void MainWindow::closeEvent(QCloseEvent* event)
{
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    if (mPartialUpdateBusy)
    {
        event->ignore();
        return;
    }
#endif
    if (!mQuitRequested && mTrayIcon && mTrayIcon->isVisible())
    {
        QSettings settings(LauncherPaths::SettingsFile(), QSettings::IniFormat);
        settings.setValue("window/geometry", saveGeometry());
        settings.setValue("window/page", mPages->currentIndex());
        hide();
        event->ignore();
        return;
    }
    if (mRunner->IsRunning())
    {
        const auto answer = QMessageBox::question(
            this, "Close the Launcher", "The game is still running. Closing the launcher closes the game too. Close both?");
        if (answer != QMessageBox::Yes)
        {
            event->ignore();
            return;
        }
        mRunner->Stop();
    }
    if (mSetup->IsBusy())
    {
        const auto answer = QMessageBox::question(
            this, "Close the Launcher", "Game setup is still in progress. Stop and close the launcher?");
        if (answer != QMessageBox::Yes)
        {
            event->ignore();
            return;
        }
    }
    QSettings settings(LauncherPaths::SettingsFile(), QSettings::IniFormat);
    settings.setValue("window/geometry", saveGeometry());
    settings.setValue("window/page", mPages->currentIndex());
    mLog->SaveSettings();
    SaveProfiles();
    event->accept();
}
