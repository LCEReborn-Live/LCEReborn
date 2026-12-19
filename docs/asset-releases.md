# Asset and update metadata releases

Game content lives outside the tracked source tree. The repository owner confirmed
redistribution authorization for the existing `assets/` inventory during this
migration. Its internal `.bundle-manifest.json` records every file and SHA-256.

The `game-assets` release serves
`https://github.com/LCEReborn-Live/LCEReborn/releases/download/game-assets/assets.zip`.
`assets.zip.sha256` accompanies that permanent URL. CI uses the content-addressed
copy pinned by `resources/game-assets.json`, so updating the public alias cannot
silently change an older source revision's inputs.

The shared GitHub action caches compressed content by lock-file hash, verifies
archive SHA-256 and length on every restore (including cache hits), rejects unsafe
ZIP paths, verifies the extracted inventory, and restores the original `assets/`
directory layout. Installers and portable distributions still contain game data.

Use **Publish game assets** with an asset source commit to publish an authorized
inventory. The job verifies the bundle manifest and skips compression/upload when
the inventory is already published. Download its `game-assets-lock` artifact and
commit the generated descriptor as `resources/game-assets.json` before building.
Never commit extracted content. Existing asset source revisions remain available
in Git history; no history rewriting is needed.

Update metadata belongs to the permanent `update-manifests` release. Names use
`<version>--LCE-<platform>-<architecture>-<kind>.json`; the permanent tag never moves.
For example, a Windows catalog URL ends in
`/releases/download/update-manifests/v1.3.9--LCE-Windows-x64-Updates.json`.
Version-qualified metadata prevents concurrent stable/nightly publication from
mixing catalogs and preserves historical install manifests used as delta baselines.
Successful publication replaces metadata for the same version only after checking
the uploaded binary package sizes and SHA-256 digests. Identical metadata is skipped.

Installers, portable archives, AppImages, servers and delta packages remain in
versioned releases. Updater metadata and payload digest checks remain mandatory.
The installer embeds the same launcher/updater; it has no separate manifest fetcher.
Infrastructure release tags are excluded from latest-version selection and marked
`latest=false` on GitHub.

Historical manifests are migrated with **Migrate update manifests**. Old launcher
versions looking in versioned releases require one full installer/portable update
after migration. The migrated launcher supports permanent metadata URLs and delta
updates from retained historical baselines.

All migration verification, tests, builds and archive creation run in GitHub Actions.
