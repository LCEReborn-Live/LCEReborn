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

For the native PC client, enable **Live → Network diagnostics** in the launcher
before launching the game. Reproduce the connection and choose **Live → Export
network diagnostics**. The JSONL includes recent route and connection events
plus the counts of STUN URLs received, accepted and applied. The
`ice_servers_applied` event records the applied count in its `accepted` field.

For a standalone Node bridge or dedicated server set `LIVE_P2P_DEBUG=1`. On
developer builds, select **Developer → Live connection route → Force ICE** to
bypass TCP and relay for game joins on the next launch. Server-list probes keep
their ordinary routes.

With a compatible host, ticketed TCP and ICE can prepare concurrently. The
guest commits one route before game traffic flows. With a legacy host the guest
tries TCP and ICE in sequence. A successful loopback test verifies transport and
framing. A test across independent networks verifies NAT traversal for that
topology.

## STUN configuration

LiveAPIv2 returns the STUN list from `LIVE_P2P_STUN_SERVERS`. The default list
contains `stun:stun.l.google.com:19302` and `stun:stun1.l.google.com:19302`.
Only `stun:` URLs are accepted. TURN URLs stay on the relay path.

The following public endpoints returned valid RFC 5389 Binding responses from
the release test host on 2026-12-08.

- `stun:stun.l.google.com:19302`
- `stun:stun1.l.google.com:19302`
- `stun:stun2.l.google.com:19302`
- `stun:stun3.l.google.com:19302`
- `stun:stun4.l.google.com:19302`
- `stun:stun.cloudflare.com:3478`
- `stun:stun.nextcloud.com:443`

The production LiveAPI advertises the project endpoint and two public STUN
providers.

```text
LIVE_P2P_STUN_SERVERS=stun:stun.lcereborn.xyz:3478,stun:stun.l.google.com:19302,stun:stun.cloudflare.com:3478
```

The project endpoint runs coturn on UDP 3478 and returned a valid STUN Binding
response from an external network.

For a deployment-owned coturn instance, use STUN-only mode with a configuration
equivalent to

```text
listening-port=3478
fingerprint
stun-only
no-auth
no-tcp
no-tls
no-dtls
no-cli
realm=stun.lcereborn.xyz
```

Set `LIVE_P2P_STUN_SERVERS=stun:stun.lcereborn.xyz:3478,...` only after probing
the endpoint from a second network. The LiveAPI response, native diagnostic
events `ice_servers_received` and `ice_servers_applied`, and the libdatachannel
ICE log should show the same accepted count. The native client keeps at most
eight STUN URLs, matching the LiveAPI validation limit.
