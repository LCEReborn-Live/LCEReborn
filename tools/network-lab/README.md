# Live P2P test lab

## Linux namespaces

Build the Go server from [LiveAPIv2](https://github.com/LCEReborn-Live/LiveAPIv2/tree/migration/go-liveapi).
Use Linux with `iproute2`, `nftables`, `coturn`, OpenSSL, curl and Node. Install the
pinned client addon with `npm ci --prefix live --ignore-scripts`.

```sh
sudo env "PATH=$PATH" LAB_API_BINARY=/absolute/path/to/liveapi \
  LAB_LOG_DIR="$PWD/network-lab-logs" bash tools/network-lab/namespaces.sh
```

The lab runs each case in isolated network namespaces, including a bridged LAN,
two routed networks, and a carrier-style second translation layer over
`100.64.0.0/10`. The symmetric case deliberately allocates different UDP ports
for STUN and peer destinations and uses connection tracking for inbound
filtering. It models this specific mapping and filtering behavior. The hole-punch
case puts one peer behind two NAT layers and the other on the simulated public
segment. The two-sided double-NAT case records whether ICE or the TLS relay
wins. The local coturn instance operates as STUN only.

The lab checks a byte-for-byte echo through the selected game route and counts
how many local game sockets the host actually opened. The cases cover blocked
STUN, blocked Direct TCP, a stalled TCP route racing ICE, TLS relay fallback,
all three forced routes, and link interruption after transfer under 5% packet
loss and 130 ms of delay in each direction. Supply `LAB_LEGACY_CLIENT_DIR` with an installed client checkout to run
new-host/old-guest and old-host/new-guest interop. The legacy client CI baseline
is commit `ab270c8e7b2ca4f6e74999f9ece902b58664add1`. Pass case names to rerun
individual scenarios. Read `results.tsv` and the per-side diagnostic logs.

## VPS and home PC

Use a staging LiveAPIv2 instance reachable over HTTPS and two test accounts.
Expose the staging relay control and game port range only if testing relay.
Use test account session tokens through the local `LAB_TOKEN` environment
variable on each machine. Install the native addon for each OS.

On a Linux VPS running the host peer:

```sh
export LAB_API_URL=https://staging.example.com LAB_OWNER=TestHost
export LCE_NETWORK_DEVELOPER_BUILD=1 LIVE_P2P_DEBUG=1
node tools/network-lab/peer.mjs host
```

On the home PC, in a shell with the guest token:

```powershell
./tools/network-lab/home.ps1 -ApiUrl https://staging.example.com -Owner TestHost
./tools/network-lab/home.ps1 -ApiUrl https://staging.example.com -Owner TestHost -Route ice
./tools/network-lab/home.ps1 -ApiUrl https://staging.example.com -Owner TestHost -Route relay
```

Swap the host and guest to test both directions. The host can publish a known
reachable mapped TCP port by setting `LAB_DIRECT_ADDRESS` and
`LAB_DIRECT_PORT`. On a home host, use `-Role host -DirectAddress upnp` to try
the normal mapping path. Forced TCP requires a working direct publication.
Keep the relay certificate verifiable, or use `-RelayCa` with a private staging
CA.

Record the selected candidate types, nomination, DataChannel open, selected
route, game byte count and the topology. To label a physical run CGNAT, verify
the ISP-facing address and the public mapping independently. The namespace
result only applies to the simulated topology.
