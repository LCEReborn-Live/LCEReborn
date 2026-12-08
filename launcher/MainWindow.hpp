#ifndef LAUNCHER_MAINWINDOW_HPP
#define LAUNCHER_MAINWINDOW_HPP

#include <QMainWindow>
#include <QPointer>
#include <QHash>
#include <QSet>
#include <QSharedPointer>
#include <QPixmap>
#include <functional>

#include "GameLog.hpp"

class GameButton;
class GameLogTab;
class GameRunner;
class NewsTab;
class QNetworkAccessManager;
class QProcess;
class QTemporaryDir;
class QLabel;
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
    void JoinLiveWorld(qint64 ownerId);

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
    void RefreshLiveCosmetics(std::function<void()> completion = std::function<void()>());
    void LiveAccount();
    void RestoreLiveSession();
    void PollLiveInvites();
    void ShowLiveInvite(qint64 ownerId, const QString& owner, const QString& world, bool friendRequest = false);
    void PollLiveFriendRequests();
    void AcceptLiveInvite(const QString& owner);
    void WaitForLiveJoin(const QString& owner, int attempt = 0, quint64 generation = 0);
    void ContinueLiveJoin();
    void LoadLivePlayerFace(qint64 userId, QLabel* target);
    void SendLivePresence();
    void OnGameStarted();
    void OnGameFinished(int exitCode, bool crashed);
    void OnImported();
    void ShowPacksNotice();
    void SaveProfiles();
    void SetStatus(const QString& text, const QColor& colour);

    ProfileStore& mStore;
    GameRunner* mRunner;
    QNetworkAccessManager* mLiveNetwork;
    QPointer<GameButton> mUpdateButton;
    QString mUpdateName;
    QString mUpdateInstallerUrl;
    QString mUpdateReleaseUrl;
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    bool mPartialUpdateBusy = false;
#endif
    GameButton* mLiveButton;
    QString mLiveName;
    QString mLiveToken;
    qint64 mLiveUserId = 0;
    bool mCosmeticsRefreshPending = false;
    std::function<void()> mCosmeticsReadyCallback;
    QString mLiveDirectory;
    QSharedPointer<QTemporaryDir> mNativeLiveDirectory;
    QSet<QString> mSeenInvites;
    QSet<qint64> mSeenFriendRequests;
    QPointer<QWidget> mInvitePopup;
    bool mInvitePollPending = false;
    bool mFriendRequestsPollPending = false;
    qint64 mPendingLiveJoinId = 0;
    QString mPendingLiveJoinOwner;
    bool mLiveSessionRestoring = false;
    bool mLiveJoinRequestPending = false;
    bool mGameLaunchPending = false;
    quint64 mLiveJoinGeneration = 0;
    QSet<qint64> mPlayerFacesPending;
    QHash<qint64, QPixmap> mPlayerFaceCache;
    QHash<qint64, qint64> mPlayerFaceFetchedAt;
    QProcess* mLiveBridge = nullptr;
    QByteArray mNetworkDiagnostics;
    QSet<QString> mGameAccountIds;
    QSet<QString> mRevokedGameAccounts;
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
