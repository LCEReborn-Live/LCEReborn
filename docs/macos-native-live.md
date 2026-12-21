# Native Live on macOS

The macOS game uses the same in-process C++ Live session as the native Windows
and Linux builds. Configure with `-DLCE_BUILD_NATIVE_LIVE=ON` (the default).
The launcher sends the session to the game; it does not start `game-session.js`.

`tools/package_macos.py` requires a native build and includes libdatachannel,
its dependency notices and the Qt frameworks in `LCEReborn.app`. Node.js and
the legacy JavaScript Live runtime are not included. `macdeployqt` processes
the game, server and transport libraries before the bundle is signed.

The macOS workflow builds separately on Intel and Apple Silicon. It runs the
native session and join-URL tests, then packages and relocates the application.
The package smoke check verifies signing, loads the native transport without
build-host library environment variables, checks the game's transport linkage,
and checks that the launcher stays running for 15 seconds.

These checks do not replace a two-player Live game test on physical Macs.
The application still uses ad-hoc signing, not Developer ID notarization.
