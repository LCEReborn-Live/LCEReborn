#ifndef LAUNCHER_MAINWINDOW_HPP
#define LAUNCHER_MAINWINDOW_HPP

#include <QMainWindow>
#include <QPointer>
#include <QSet>

#include "GameLog.hpp"

class GameButton;
class GameLogTab;
class GameRunner;
class NewsTab;
class QJsonObject;
class Panorama;
class PlayButton;
class ProfileStore;
class QBoxLayout;
class QStackedWidget;
class QSystemTrayIcon;
class SetupPage;
class ShadowLabel;
class TabbedPanel;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(ProfileStore& store, QWidget* parent = nullptr);

protected:
    void closeEvent(QCloseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void ShowPage(int index);
    void ShowProfileMenu();
    void RefreshProfiles();
    void RefreshStatus();
    void Play();
    void DownloadLauncherUpdate();
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    void DownloadFullUpdate(const QString& root, const QUrl& releasePage, const QString& reason);
#endif
    void StartGame();
    void OpenAccount();
    void AdoptGameAccount();
    void PollInbox();
    void ReadInbox(const QJsonObject& inbox);
    void ShowNotice(const QString& onlineId, const QString& avatar, const QString& world, const QString& inviteId,
                    const QString& sessionId);
    void AcceptInvite(const QString& sessionId);
    void OnGameStarted();
    void OnGameFinished(int exitCode, bool crashed);
    void OnImported();
    void ShowPacksNotice();
    void SaveProfiles();
    void SetStatus(const QString& text, const QColor& colour);

    ProfileStore& mStore;
    GameRunner* mRunner;
    QPointer<GameButton> mUpdateButton;
    QString mUpdateName;
    QString mUpdateInstallerUrl;
    QString mUpdateReleaseUrl;
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    bool mPartialUpdateBusy = false;
#endif
    GameButton* mNetworkButton;
    QString mAccountToken;
    QString mAccountName;
    QString mGameProfileId;
    QString mPendingInvite;
    QSet<QString> mSeenInvites;
    QSet<QString> mSeenFriendRequests;
    QPointer<QWidget> mNotice;
    bool mInboxPending = false;
    bool mInboxAvailable = true;
    Panorama* mPanorama;
    QStackedWidget* mRoot;
    QBoxLayout* mShellLayout;
    TabbedPanel* mTabs;
    QStackedWidget* mPages;
    SetupPage* mSetup;
    NewsTab* mNews;
    GameLogTab* mLog;
    GameButton* mProfileButton;
    PlayButton* mPlay;
    ShadowLabel* mStatus;
    bool mHiddenForGame = false;
    bool mCloseAfterGame = false;
    QSystemTrayIcon* mTrayIcon = nullptr;
    bool mQuitRequested = false;
};

#endif
