#include "ProfileDialog.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QPointer>
#include <QVBoxLayout>

#include "LauncherPaths.hpp"
#include "Widgets.hpp"

namespace
{
struct Language
{
    const char* code;
    const char* name;
};

const Language kLanguages[] = {
    {"", "System language"},    {"en", "English"},       {"fr", "Français"},           {"de", "Deutsch"},
    {"it", "Italiano"},         {"es", "Español"},       {"pt", "Português"},          {"nl", "Nederlands"},
    {"ru", "Русский"},          {"ja", "日本語"},        {"ko", "한국어"},             {"zh-Hans", "简体中文"},
    {"zh-Hant", "繁體中文"},
};
}

ProfileDialog::ProfileDialog(const ProfileStore& store, const Profile& profile, bool isNew, QWidget* parent)
    : QDialog(parent), mStore(store), mProfile(profile), mName(new QLineEdit(profile.name, this)),
      mUsername(new QLineEdit(profile.username, this)), mUuid(new QLabel(this)),
      mGameDir(new QLineEdit(QDir::toNativeSeparators(profile.gameDir), this)), mLanguage(new QComboBox(this)),
      mAfterLaunch(new QComboBox(this)),
      mSplitScreen(new QCheckBox("Allow additional local players on separate devices", this)),
      mJoinPrompt(new QCheckBox("Show a join prompt when a world loads", this))
{
    setWindowTitle(isNew ? "New Profile" : "Edit Profile");
    setMinimumWidth(640);

    mUsername->setMaxLength(16);
    mUuid->setObjectName("Muted");
    mUuid->setTextInteractionFlags(Qt::TextSelectableByMouse);
    mGameDir->setPlaceholderText(QDir::toNativeSeparators(LauncherPaths::DataDir()));
    for (const Language& language : kLanguages)
    {
        mLanguage->addItem(QString::fromUtf8(language.name), QString(language.code));
        if (profile.language == language.code)
            mLanguage->setCurrentIndex(mLanguage->count() - 1);
    }
    mAfterLaunch->addItem("Keep the launcher open", static_cast<int>(AfterLaunch::KeepOpen));
    mAfterLaunch->addItem("Hide the launcher until the game closes", static_cast<int>(AfterLaunch::Hide));
    mAfterLaunch->addItem("Close the launcher", static_cast<int>(AfterLaunch::Close));
    mAfterLaunch->setCurrentIndex(mAfterLaunch->findData(static_cast<int>(profile.afterLaunch)));
    mSplitScreen->setChecked(profile.splitScreen);
    mSplitScreen->setToolTip("Off: one player can switch between keyboard/mouse and a controller during play.\n"
                            "On: each local player has a separate device; use the join button to add a player.");
    mJoinPrompt->setChecked(profile.joinPrompt);
    mJoinPrompt->setEnabled(profile.splitScreen);
    connect(mSplitScreen, &QCheckBox::toggled, mJoinPrompt, &QCheckBox::setEnabled);

    auto* browse = new QPushButton("Browse…", this);
    auto* gameDirRow = new QHBoxLayout;
    gameDirRow->addWidget(mGameDir, 1);
    gameDirRow->addWidget(browse);
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString folder = QFileDialog::getExistingDirectory(this, "Choose the game folder",
                                                                 mGameDir->text().isEmpty() ? LauncherPaths::DataDir()
                                                                                            : mGameDir->text());
        if (!folder.isEmpty())
            mGameDir->setText(QDir::toNativeSeparators(folder));
    });

    auto* form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignRight);
    form->setVerticalSpacing(10);
    form->addRow("Profile name", mName);
    mMode = new QComboBox(this);
    mMode->addItems({"Offline", "LCE Live"});
    mMode->setCurrentIndex(profile.live ? 1 : 0);
    mAccount = new QComboBox(this);
    mSession = new QLabel(this);
    mSession->setWordWrap(true);
    auto* accounts = new QHBoxLayout;
    auto* link = new QPushButton("Link Account", this);
    auto* retry = new QPushButton("Sign in again", this);
    auto* unlink = new QPushButton("Unlink profile", this);
    auto* logout = new QPushButton("Sign out account", this);
    auto* remove = new QPushButton("Remove account", this);
    accounts->addWidget(link); accounts->addWidget(retry); accounts->addWidget(unlink);
    auto* management = new QHBoxLayout;
    management->addWidget(logout); management->addWidget(remove);
    form->addRow("Mode", mMode);
    form->addRow("Live account", mAccount);
    form->addRow("Session", mSession);
    form->addRow(accounts);
    form->addRow(management);
    connect(&store.Accounts(), &LiveAccounts::Changed, this, &ProfileDialog::RefreshAccounts);
    connect(mAccount, &QComboBox::currentIndexChanged, this, [this] {
        mProfile.accountId = mAccount->currentData().toString();
        const auto* record = mStore.Accounts().Find(mProfile.accountId);
        mSession->setText(record ? record->status + (record->ready && !record->persisted
            ? " (until the launcher closes)" : "") : "No account linked");
    });
    connect(mMode, &QComboBox::currentIndexChanged, this, [this](int mode) {
        mAccount->setEnabled(mode == 1);
        mUsername->setEnabled(mode == 0);
    });
    const auto signIn = [this](bool repeat) {
        QPointer<ProfileDialog> target(this);
        mStore.Accounts().Link(this, [target](QString id) {
            if (!target) return;
            target->mProfile.accountId = id;
            target->mMode->setCurrentIndex(1);
            target->RefreshAccounts();
        }, repeat ? mProfile.accountId : QString());
    };
    connect(link, &QPushButton::clicked, this, [signIn] { signIn(false); });
    connect(retry, &QPushButton::clicked, this, [signIn] { signIn(true); });
    connect(unlink, &QPushButton::clicked, this, [this] {
        mProfile.accountId.clear(); RefreshAccounts();
    });
    connect(logout, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, "Sign out account",
            "Sign out this account for every profile that uses it? Other accounts stay signed in.") == QMessageBox::Yes)
            mStore.Accounts().SignOut(mProfile.accountId);
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, "Remove account",
            "Remove this saved account and its session? Profiles referencing it will require linking again.") == QMessageBox::Yes)
            mStore.Accounts().Remove(mProfile.accountId);
    });
    RefreshAccounts();
    mAccount->setEnabled(profile.live);
    mUsername->setEnabled(!profile.live);
    form->addRow("Offline username", mUsername);
    form->addRow("Offline identity", mUuid);
    form->addRow("Game folder", gameDirRow);
    form->addRow("Language", mLanguage);
    form->addRow("When the game starts", mAfterLaunch);
    form->addRow("Split screen", mSplitScreen);
    form->addRow("Join prompt", mJoinPrompt);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &ProfileDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &ProfileDialog::reject);

    auto* panel = new GamePanel(this);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(panel);
    auto* heading = new QLabel(windowTitle(), panel);
    heading->setObjectName("Heading");
    auto* layout = new QVBoxLayout(panel);
    layout->setSpacing(14);
    layout->addWidget(heading);
    layout->addLayout(form);
    layout->addWidget(buttons);

    mUuid->setText(mProfile.uuid);
}

void ProfileDialog::accept()
{
    const QString name = mName->text().trimmed();
    const QString username = mUsername->text().trimmed();
    QString reason;
    if (name.isEmpty())
    {
        QMessageBox::warning(this, windowTitle(), "Give the profile a name.");
        return;
    }
    if (mStore.NameInUse(name, mProfile.id))
    {
        QMessageBox::warning(this, windowTitle(), QString("There's already a profile called %1.").arg(name));
        return;
    }
    if (!ProfileStore::CheckUsername(username, &reason))
    {
        QMessageBox::warning(this, windowTitle(), reason);
        return;
    }
    const QString gameDir = QDir::fromNativeSeparators(mGameDir->text().trimmed());
    if (!gameDir.isEmpty() && !QDir::isAbsolutePath(gameDir))
    {
        QMessageBox::warning(this, windowTitle(), "Choose a full path for the game folder, or leave it empty.");
        return;
    }

    mProfile.name = name;
    mProfile.live = mMode->currentIndex() == 1;
    mProfile.accountId = mAccount->currentData().toString();
    mProfile.username = username;
    mProfile.gameDir = gameDir;
    mProfile.language = mLanguage->currentData().toString();
    mProfile.afterLaunch = static_cast<AfterLaunch>(mAfterLaunch->currentData().toInt());
    mProfile.splitScreen = mSplitScreen->isChecked();
    mProfile.joinPrompt = mJoinPrompt->isChecked();
    QDialog::accept();
}

bool ProfileDialog::Run(QWidget* parent, ProfileStore& store, const Profile& profile, bool isNew)
{
    ProfileDialog dialog(store, profile, isNew, parent);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    store.Put(dialog.Result());
    store.Select(dialog.Result().id);
    QString error;
    if (!store.Save(&error))
    {
        QMessageBox::warning(parent, "Profiles", error);
        return false;
    }
    return true;
}

void ProfileDialog::RefreshAccounts()
{
    const QString selected = mProfile.accountId;
    mAccount->blockSignals(true);
    mAccount->clear();
    mAccount->addItem("Not linked", QString());
    for (const auto& record : mStore.Accounts().Records())
        mAccount->addItem(record.name + " (" + record.id + ")", record.id);
    if (!selected.isEmpty() && mAccount->findData(selected) < 0)
        mAccount->addItem("Missing account (" + selected + ")", selected);
    mAccount->setCurrentIndex(qMax(0, mAccount->findData(selected)));
    mAccount->blockSignals(false);
    const auto* record = mStore.Accounts().Find(selected);
    mSession->setText(record ? record->status + (record->ready && !record->persisted
        ? " (until the launcher closes)" : "") : "Sign in or link an account");
}
