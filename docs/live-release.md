# LCEReborn Live releases

The `Windows and Linux build and release` workflow builds both clients from the
tagged source commit and packages the native Live transport. Linux gets an
AppImage, a portable `.tar.gz` and a Flatpak for each architecture. Windows gets a
per-user installer and portable ZIP. Pushes to `main` and `live-integration`
and pull requests to `main` build both platforms and publish workflow artifacts
without creating a GitHub Release.

To publish a release, merge the client changes, create and push a version tag
such as `v0.1.0`, then wait for the workflow to finish. The GitHub Release gets
`LCEReborn-Live-Installer-0.1.0.exe`,
`LCEReborn-Live-Portable-0.1.0.zip`,
`LCEReborn-Live-Linux-0.1.0.AppImage`, and
`LCEReborn-Live-Linux-Portable-0.1.0.tar.gz`.

The packages contain the executables, launcher resources, open-source runtime
dependencies, and Live networking scripts. They do not contain game content,
player profiles, saves, account tokens, or cosmetics. On first launch, players
must import their own base game and Update 688 dumps through the launcher.

The client keeps its Live API endpoint in the launcher source. The workflow does
not replace it or require API credentials to compile the client.

The API endpoint is `https://api.lcereborn.xyz`; browser sign-in opens
`https://lcereborn.xyz/authorize`. The same saved account tokens remain valid.
Existing releases using `api.kerneldev.qzz.io` continue to work through the
legacy server alias. Relay addresses come from the API rather than being
hardcoded in the client.

## Browser joins

The Windows installer registers `lcereborn://join/<owner-id>` for the current
user. Linux users can select **Enable browser joins** in Friends to register a
per-user desktop handler; an AppImage registers its stable AppImage path, while
a portable archive registers the current launcher path. Moving a portable
folder requires registering again. Windows portable users can use the same
button.

Join links contain only a positive account ID. The launcher checks the world
directory using its own saved session, then the client obtains the
usual direct/relay join ticket. A website sign-in does not transfer credentials
to the launcher or grant access to private worlds. Existing running launcher
instances receive the request through a local socket restricted to the user;
the per-installation lock prevents a duplicate launcher instance.

If the game is closed, the selected profile starts before the join command is
queued. If a world is already open, the player must return to the main menu;
the existing in-game invitation handler consumes the command there.

Configure with `-DLCE_BUILD_LIVE_JOIN_TESTS=ON` to build
`LCERebornLiveJoinUrlTest` (strict link validation) and
`LCERebornLiveJoinIpcTest` (local forwarding). The IPC test takes the path to a
launcher copied into an isolated test folder with its Qt dependencies; do not
point it at an in-use player installation. In headless runs set
`QT_QPA_PLATFORM=offscreen` and include Qt's offscreen platform plugin.

## Linux Flatpak

Choose the release bundle matching your CPU. The ARM64 filename includes
`-ARM64`. With Flatpak and the Flathub remote configured, run these commands
from the download directory, adjusting the version and architecture as needed.

```sh
flatpak install --user --bundle ./LCEReborn-Live-Linux-1.5.0.flatpak
flatpak run xyz.lcereborn.Live
```

Use the same install command with the newer bundle to update. The launcher
opens the release page instead of modifying the read-only installation.
Profiles and imported files live under `~/.var/app/xyz.lcereborn.Live/data/LCEReborn/`.
Place game dumps in Downloads for read-only import. The desktop entry handles
`lcereborn://` links. Select LCEReborn Live when the desktop asks.
For controllers on Flatpak 1.16 or newer, grant input access if needed with
`flatpak override --user --device=input xyz.lcereborn.Live`.

To build locally, use the matching native portable archive produced by
`python tools/build_linux.py`. Run from the repository root on the target CPU.

```sh
flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
flatpak install --user flathub org.freedesktop.Platform//25.08 org.freedesktop.Sdk//25.08
bash tools/flatpak/build.sh build/LCEReborn-linux-*.tar.gz build/LCEReborn.flatpak
```

The packager requires libdatachannel and rejects legacy Node.js builds.
The release workflow installs the resulting bundle on each native runner.

## Portable and AppImage updates

On Linux x64 and ARM64, **Update** uses the manifests published with stable
releases. A portable installation downloads a patch containing the changed
files when a patch exists for its installed manifest. An AppImage copies
matching blocks from the installed image and downloads the remaining byte
ranges. The launcher checks SHA-256 before applying either update and shows
the full download link when a partial update is unavailable. Reopen the
launcher after applying the update. Install one full release that includes
this feature to start using it.
