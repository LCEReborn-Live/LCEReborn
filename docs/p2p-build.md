# Building the direct P2P bridge

The PC bridge uses the pinned `node-datachannel` native addon for ICE/STUN and
a reliable, ordered DataChannel. It is distributed with the existing Node.js 22
runtime. Players do not install Node or npm themselves.

## Release builds

The Windows workflow and `tools/build_linux.py` prepare the dependencies
automatically before packaging. Preparation runs `npm ci --ignore-scripts`
against `live/package-lock.json` in an isolated build directory. npm's target
OS, CPU and libc are explicit. Only the matching native package is accepted.

Release packaging expects committed source changes and a clean working tree.
For a local test package from uncommitted changes, pass `--allow-dirty` to
`tools/package_pc.py` or `tools/build_linux.py` explicitly.

For a manual Windows x64 build:

```powershell
python tools/build/prepare_p2p.py --platform win-x64 --output build/pc/live-p2p --node build/pc/live-runtime/node.exe
python tools/package_pc.py --build build/pc
```

For a manual native GNU/Linux build, replace `linux-x64` with `linux-arm64`
when building on aarch64:

```sh
python tools/build/prepare_p2p.py --platform linux-x64 --output build/pc/live-p2p --node build/pc/live-runtime/node
python tools/package_pc.py --build build/pc
```

`--node` runs a native import smoke test. When preparing another platform's
dependency tree for inspection, omit it; a foreign native addon cannot be
executed on the build host. Release packaging always repeats the smoke test
with the actual bundled Node 22 binary on the target platform.

The packager verifies the preparation manifest, source package/lock hashes,
dependency versions, ELF/PE architecture and every distributed runtime file.
It rejects missing, stale or wrong-platform dependencies. The `.node` addon
and all accompanying runtime licenses are included. Linux minimum glibc
reporting includes the addon. A developer's `live/node_modules` is explicitly
excluded from release packaging.

## Development

With Node.js 22 or newer and npm installed, run:

```sh
npm ci --prefix live --ignore-scripts --include=optional
node --test tools/tests/rtc_stream_test.mjs
```

Do not copy that `node_modules` directory into another platform's package.
The native packages for this release are Windows x64 MSVC, Linux x64 GNU and
Linux ARM64 GNU. The Node addon is not a native Wii U or Switch transport.

If the addon cannot load, the bridge keeps its existing direct TCP and relay
paths. This runtime fallback is for compatibility; release packaging still
requires a functioning native addon so a broken P2P build is not silently
shipped.

Native dependency sources and notices are recorded in `tools/package/p2p/`.
To update the addon, update the exact package version and lock, review its
native dependency notices, prepare each target again, and run the native
smoke test on Windows x64, Linux x64 and Linux ARM64.

## Network diagnostics

Build the Qt launcher with CMake configuration `Debug` (not `Release` or `RelWithDebInfo`). Its Developer menu offers Network diagnostics and Force ICE only, both applied on the next game launch. Release launchers compile out the menu and remove all three developer environment flags before launching the bridge. The bridge emits `[live-network]` JSON lines to stderr, visible in the launcher log, with candidate categories, RTC state, route choice, elapsed times and sanitized failure codes. Export only these lines for troubleshooting; other logs may contain identifying data. For a standalone developer bridge invocation, set `LCE_NETWORK_DEVELOPER_BUILD=1` and `LIVE_P2P_DEBUG=1`; set `LIVE_P2P_FORCE_ICE=1` to test an actual join without TCP or relay fallback. Status probes keep their ordinary routing. An `ice_test_ready` event means the direct DataChannel and host handshake succeeded; `ice_test_failed` indicates failure; `ice_test_skipped` means TCP won, not that ICE failed. Verify game traffic and test across separate NATs to establish actual NAT traversal.

Direct TCP has a 350 ms head start, followed by concurrent ICE. The ICE route has a 16-second cap within the existing 25-second join budget. Relay remains the fallback. Run `node --test tools/tests/network_routing_test.mjs tools/tests/rtc_stream_test.mjs` before packaging; test actual connections across separate NATs as well.
