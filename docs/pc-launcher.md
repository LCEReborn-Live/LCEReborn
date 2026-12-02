# PC launcher

`LCERebornLauncher` imports your game files, keeps your profiles and starts the game. It comes with every release.

## Setting up

The first time you open it, setup asks for:

1. **Base game:** your dump of the game
2. **Update 688:** your dump of the update
3. **Import:** copies the game into `assets/`

"Re-import game files" in the Profiles tab runs setup again.

## Your DLC

Packs you own don't load from the game files. Copy their folders from `content/WiiU/DLC` in your update dump into the packs folder. The launcher has a button that opens it.

## Profiles

On Linux, the launcher remembers Live sign-ins through the desktop keyring. Install
`libsecret-tools` on Debian or Ubuntu to provide `secret-tool`, and unlock the
keyring for your desktop session. If the keyring is unavailable, the login lasts
until the launcher closes.

Each profile has its own name, game folder and language, and can turn split screen and the join prompt on or off. Game Log shows the game's output. News combines releases from LCEReborn Live and the original LCEReborn project. When a newer Live release is available, **Update** downloads and opens its Windows installer. Portable copies open the release page so you can download the new archive.

To use a keyboard/mouse and a controller for the same player, edit the profile
and turn **Split screen** off. During play, use the device you want to control
Player 1; no world reload is required. With split screen on, devices belong to
separate players and additional players join explicitly. **Join prompt** controls
the automatic invitation when a world loads; pressing an unused device can still
show the invitation.

## Accounts and local players

Edit a profile to choose **Offline** or **LCE Live**. Use **Link Account** to
authorize in the browser, or select an account already added to the launcher.
Each profile keeps its original offline UUID when switching modes. Live identities
are derived from the verified account ID and remain the same on other PCs.

**Unlink profile** changes only that profile. **Sign out account** ends the shared
session for profiles referencing that account; **Remove account** also removes
its saved account entry. Other accounts remain signed in. Expired Live profiles
require sign-in and never silently become offline players.

With split screen enabled, join on another device and choose a saved profile in
**Who is playing?** Busy profiles/accounts and unavailable sessions cannot join.
Cancel leaves the player slots unchanged. Players share the current world and
game folder, but keep separate identities, cosmetics, achievements and statistics.
The primary Live account owns the world's Live relay session.

Windows stores each session using DPAPI. If protected storage is unavailable,
including on platforms without a secure-store implementation, the editor labels
the session as lasting only until the launcher closes. Tokens are not stored in
the profiles JSON or passed on the game's command line.

Accounts available at game launch are prepared for the profile picker. After
adding an account or signing in again during play, restart the game to refresh
that list. A secondary account that cannot be verified does not block the primary
player from starting; its Live profile remains unavailable.

LAN hosting and discovery remain available with Live enabled. The game listens
on network interfaces and advertises public LAN worlds; Live uses the same
listener. The launcher uses the same game executable for offline and Live play.

## Where files go

- **Windows:** next to the launcher
- **Linux:** `~/.local/share/LCEReborn` (or `$XDG_DATA_HOME`)

## Building it

```
python tools/build/qt.py
```

installs Qt into `build/qt/`, and the PC build then builds the launcher too. Pass `-DLCE_BUILD_LAUNCHER=OFF` to skip it.

If you add release icons to `launcher/BlockIcons.cpp`, add them at the end and run `python tools/check_launcher_blocks.py`.
