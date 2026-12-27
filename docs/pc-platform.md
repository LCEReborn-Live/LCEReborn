# PC version

The PC version runs natively on Windows and Linux. It doesn't emulate anything. Most people start it from the launcher ([pc-launcher.md](pc-launcher.md)).

Linux builds cover x86-64 and ARM64 (aarch64). ARM64 artifacts have `ARM64` in their names: the launcher AppImage, portable client archive and dedicated server archive. Choose the package matching your CPU; the launcher update check selects the same architecture.

The ARM64 client is built natively on `ubuntu-24.04-arm` using an Ubuntu 24.04 container, ARM64 Qt 6.12 and ARM64 Node.js. It requires glibc 2.39 or newer, a desktop session and OpenGL 3.3. x86-64 retains its Ubuntu 22.04 build baseline. The server needs no desktop or OpenGL. Package README files report the actual required glibc version. A 32-bit ARM OS is not supported.

`python tools/build_linux.py` builds for the host architecture; Docker images and build/Qt volumes are separated by architecture. The release workflow builds both architectures and includes both sets of assets.

## Files and folders

By default the game reads `assets/`, `packs/` and `resources/`, and writes to `saves/`, all relative to where it runs. You can change these with `--content-dir`, `--packs-dir`, `--resource-dir` and `--save-dir`.

Other launch options:

| Option | What it does |
| --- | --- |
| `--username` | Player name |
| `--language` | Game language |
| `--uuid` | Player identity |
| `--world <name>` | Load a world from `saves/games/` straight away |
| `--join <address>` | Join a server straight away |
| `--help` | List every option |

## Multiplayer

PC and Wii U players can play together.

- **Hosting:** online games use port 25570 by default. Press X (Y on Wii U) on the Create or Load screen to open Online Settings.
- **Open to LAN:** opens a world you started offline, from the pause menu.
- **Joining:** the Join tab lists games on your network. Add Server saves any other address.

When signed in to LCE Live, the primary player's game UUID is derived from the
Live account ID. The same Live account therefore keeps the same player identity
and world progress on every device. Without a Live session, the launcher
profile UUID is used.

Live achievement progress is also shared by account. The client downloads the
account's unlocked achievements, merges them with local progress, and uploads
the combined result. Changing devices therefore preserves achievement progress
without replacing locally earned progress.

## Dedicated server

`LCERebornServer` runs a world with no window. Releases provide separate Windows ZIP and Linux tar.gz server downloads; it also remains in the full portable client package. See [dedicated server setup](dedicated-server.md) for headless installation and startup.

- **Windows:** run it from the package folder.
- **Linux:** extract the tar.gz and run it from the package folder, using its bundled `assets/` directory. The AppImage starts the launcher only.

The first start writes `server.properties` to the saves folder. Edit it and restart to apply changes. Useful settings:

- `world`: which world folder to load (it's created if missing)
- `motd`: the message shown in the server list (Java-style `&` colour codes work)
- `texture-pack`: a pack to send to players
- `autosave-minutes`: how often to save

Put a 64x64 `server-icon.png` next to it for a custom icon. Type commands into the console without the `/`, plus `save-all` and `stop`. Ctrl+C saves and stops too.

## Packs

The packs that came free with the game load automatically. Anything else goes in the packs folder as a `.pck` file, or as a folder holding one. On Wii U that's `wiiu/LCEReborn/packs` on the SD card. Packs on the main menu shows what's loaded.

If a server uses a pack you don't have, it'll offer to send it to you. Downloaded packs are cached, so you won't be asked twice.

## Shader packs

On desktop, OptiFine and Iris shader packs go in `shaderpacks/` in the save folder, as `.zip` files or folders. Pick one in Settings > More Options > Shaders. Shaders only work with one player on screen. Nintendo Switch does not support shader packs.

## Video settings

Settings > More Options has the settings the console never let you change:

- Render distance, up to 32 chunks
- Simulation distance
- FOV, from 30 to 110
- Fancy graphics, smooth lighting, particles and biome blend

## Chat and commands

Messages can use `&` colour codes. Commands follow Java 1.12, with a few from 1.13, and include `/give`, `/tp`, `/gamemode`, `/time`, `/weather`, `/fill`, `/execute` and more. `/help` lists what you can use. Selectors like `@p`, `@a` and `@e[type=zombie,r=10]` work too.

## Logs and crashes

Logs go to `logs/latest.log`. If the game crashes, a report is written to `crash-reports/`. Please include it when you report a bug.

## Building

```
python tools/build/deps.py build/deps
python tools/build/layout.py build/deps build/third_party
python tools/build/qt.py
cmake -S . -B build/pc -G Ninja -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl
cmake --build build/pc
```

- **Windows:** run this from a Visual Studio x64 developer prompt.
- **Linux:** leave out the compiler options to use your system's clang or GCC. You'll need CMake 3.24+, Ninja and SDL's development packages (`tools/build/Dockerfile.linux` lists them).

`python tools/build_linux.py` builds the Linux version in Docker from any system. `python tools/package_pc.py` packages a build for players, and `python tools/release_pc.py` publishes it as a GitHub release.

The LCEReborn Live workflow also builds a Linux AppImage and portable archive with the Live bridge and bundled Node.js runtime. See [live-release.md](live-release.md) for browser joins and release tags.
