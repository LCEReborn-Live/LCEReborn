# Native macOS client (work in progress)

The port starts from the native Live implementation in `release/v1.3.9`.
The client uses C++/Qt and libdatachannel; Node.js is not packaged or required.
Intel (`x86_64`) and Apple Silicon (`arm64`) are built and packaged separately.

## Build on a Mac

Install Xcode command-line tools, Git, Python 3.11 or newer, CMake and Ninja.
Fetch Git LFS assets before preparing the package. These are build dependencies,
not requirements for players.

```sh
python3 tools/build/deps.py build/deps
python3 tools/build/layout.py build/deps build/third_party
python3 tools/build/qt.py
python3 tools/bundled_assets.py
cmake -S . -B build/macos -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES="$(uname -m)" \
  -DLCE_BUILD_NATIVE_LIVE=ON -DLCE_BUILD_LIVE_JOIN_TESTS=ON \
  -DLCE_BUILD_GAME_DOWNLOAD_TESTS=ON -DLCE_BUILD_PROFILE_TESTS=ON
cmake --build build/macos --parallel 3
python3 tools/package_macos.py --build build/macos \
  --output build/macos-package --arch "$(uname -m)"
```

Use a fresh output directory when packaging. The packager preserves Qt bundle
symlinks, deploys dependencies with `macdeployqt`, rejects absolute non-system
library references and build rpaths, verifies the target architecture, and
rejects legacy Node runtime files. It produces a ZIP and SHA-256 sidecar.
Signing currently uses an ad-hoc signature; it is not Developer ID signing or
notarization. The archive checksum is an integrity value, not publisher identity.

## Verification status

Local Python package-audit tests can run on Windows:

```sh
python -m unittest discover -s tools/tests -p test_macos_package.py
```

The macOS workflow includes native Live, URL parser, profile, downloader and
Keychain checks. Keychain tests create and delete a uniquely named test item.
No successful macOS workflow or packaged launch has been recorded yet.

Remaining acceptance checks include cold/warm browser invitations, persisted
accounts, microphone permissions, game rendering, saves, controllers,
split-screen, audio, Discord and cross-platform TCP/ICE/relay sessions.

macOS updates use pinned Sparkle 2.11.0 for signed archive verification,
out-of-process replacement and relaunch. Configure
`LCE_MACOS_UPDATE_FEED` (an HTTPS appcast URL for the target architecture) and
`LCE_MACOS_UPDATE_PUBLIC_KEY` (the publisher's Ed25519 public key). Without
these, the Update action reports missing configuration. It does not silently
accept unsigned archives. Keep the private key in publisher-controlled storage,
never in CMake arguments or source control. Feed publication, signature
verification and replacement/recovery still require end-to-end validation.
The workflow reads repository variables `MACOS_ARM64_UPDATE_FEED`,
`MACOS_X64_UPDATE_FEED` and `MACOS_UPDATE_PUBLIC_KEY`. Bump
`LCE_MACOS_BUNDLE_VERSION` for a new published version. Generate each architecture's
appcast with Sparkle's `generate_appcast` tool against the final signed archives;
retain the signing key in the publisher's Keychain or CI secret storage. No feed
or update signing key is provisioned by this branch.

The system OpenGL implementation supports at most 4.1. The existing shader
pipeline includes optional compute passes requiring GLSL 430. Full shader-pack
parity with newer Windows/Linux OpenGL drivers is therefore unresolved; the
4.1 context selection is not a solution to that limitation.
