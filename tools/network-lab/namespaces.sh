#!/usr/bin/env bash
set -euo pipefail

if [[ $(id -u) != 0 ]]; then
  echo 'Run the lab as root inside Linux, WSL2 or a disposable CI runner.' >&2
  exit 2
fi
for command in ip nft tc turnserver openssl curl node timeout; do
  command -v "$command" >/dev/null || { echo "Missing lab dependency: $command" >&2; exit 2; }
done
: "${LAB_API_BINARY:?Set LAB_API_BINARY to the compiled Go liveapi binary}"
lab=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
api_binary=$(realpath -- "$LAB_API_BINARY")
logdir=$(realpath -m -- "${LAB_LOG_DIR:-network-lab-logs}")
mkdir -p -- "$logdir"
[[ -x $api_binary ]] || { echo 'The Go binary is not executable.' >&2; exit 2; }
results="$logdir/results.tsv"
printf 'scenario\tresult\troute\n' > "$results"

new_ns() {
  local role=$1
  local name="$prefix-$role"
  ip netns add "$name"
  owned+=("$name")
  ip -n "$name" link set lo up
}
ns() {
  local role=$1
  shift
  ip netns exec "$prefix-$role" "$@"
}
link_pair() {
  local side=$1 dev=$2 addr=$3 other=$4 peer=$5 other_addr=$6
  links=$((links+1))
  local a="l${BASHPID}a$links" b="l${BASHPID}b$links"
  ip link add "$a" type veth peer name "$b"
  ip link set "$a" netns "$prefix-$side"
  ip link set "$b" netns "$prefix-$other"
  for end in "$side $a $dev $addr" "$other $b $peer $other_addr"; do
    read -r end_ns end_veth end_dev end_addr <<< "$end"
    ip -n "$prefix-$end_ns" link set "$end_veth" name "$end_dev"
    [[ $end_addr == '-' ]] || ip -n "$prefix-$end_ns" addr add "$end_addr" dev "$end_dev"
    ip -n "$prefix-$end_ns" link set "$end_dev" up
  done
}
wan_link() {
  local side=$1 dev=$2 addr=$3
  link_pair "$side" "$dev" "$addr/24" wan "sw-$side" -
  ip -n "$prefix-wan" link set "sw-$side" master br0
}
forwarding() {
  ns "$1" sysctl -qw net.ipv4.ip_forward=1
}
nat() {
  local router=$1 outside=$2 mapping=$3
  local rules='oifname "uplink" masquerade'
  if [[ $mapping == symmetric ]]; then
    rules="oifname \"uplink\" udp dport 3478 snat to $outside:43000-43999
      oifname \"uplink\" meta l4proto udp snat to $outside:44000-44999
      oifname \"uplink\" masquerade"
  fi
  forwarding "$router"
  ns "$router" nft -f - <<NFT
table ip lab {
  chain postrouting {
    type nat hook postrouting priority srcnat; policy accept;
    $rules
  }
  chain forward {
    type filter hook forward priority filter; policy drop;
    ct state established,related accept
    iifname "inside" oifname "uplink" accept
  }
}
NFT
}
routed() {
  local client=$1 router=$2 subnet=$3 outer=$4
  new_ns "$router"
  wan_link "$router" uplink "$outer"
  link_pair "$client" uplink "$subnet.2/24" "$router" inside "$subnet.1/24"
  ip -n "$prefix-$client" route add default via "$subnet.1"
  forwarding "$router"
  ip -n "$prefix-svc" route add "$subnet.0/24" via "$outer"
}
rule() {
  local where=$1 protocol=$2 port=$3
  ns "$where" nft -f - <<NFT
table inet blocked_transport {
  chain output {
    type filter hook output priority filter; policy accept;
    $protocol dport $port counter drop
  }
}
NFT
}
stop_lab() {
  local name children pid
  for name in "${owned[@]}"; do
    children=$(ip netns pids "$name" || true)
    for pid in $children; do kill "$pid" 2>/dev/null || true; done
  done
  for name in "${owned[@]}"; do
    children=$(ip netns pids "$name" || true)
    for pid in $children; do kill -KILL "$pid" 2>/dev/null || true; done
    ip netns del "$name" || true
  done
  rm -f -- "$scratch/key.pem" "$scratch/cert.pem" "$scratch/live.db" "$scratch/live.db-wal" "$scratch/live.db-shm" "$scratch/host.ready" "$scratch/guest.ready"
  rmdir -- "$scratch" || true
}
wait_path() {
  local file=$1 pid=$2
  for _ in $(seq 1 100); do
    [[ -f $file ]] && return 0
    kill -0 "$pid" 2>/dev/null || return 1
    sleep .2
  done
  return 1
}
identity() {
  local name=$1 body
  body="{\"username\":\"$name\",\"password\":\"namespace-test-identity-only\"}"
  ns svc curl -fsS -o /dev/null -H 'Content-Type: application/json' -d "$body" "$api/v1/accounts"
  ns svc curl -fsS -H 'Content-Type: application/json' -d "$body" "$api/v1/sessions" |
    node --input-type=module -e 'import fs from "node:fs"; const t=JSON.parse(fs.readFileSync(0)).token; if (!/^[a-f0-9]{64}$/.test(t)) process.exit(1); process.stdout.write(t);'
}
log_has() {
  if ! grep -Eq "$2" "$1"; then
    echo "Expected diagnostic missing in $(basename "$1"): $2" >&2
    return 1
  fi
}
scenario() {
  local name=$1
  local output="$logdir/$1"
  prefix="lce-$BASHPID" links=0
  owned=()
  scratch=$(mktemp -d -t live-ns.XXXXXXXX)
  trap 'stop_lab' EXIT
  mkdir -p -- "$output"
  new_ns wan
  ip -n "$prefix-wan" link add br0 type bridge
  ip -n "$prefix-wan" link set br0 up
  new_ns svc
  new_ns host
  new_ns guest
  wan_link svc uplink 198.18.0.10

  local stun= direct= want=direct_p2p forced=auto game_cut= host_client= guest_client=
  local api=http://198.18.0.10:8080
  case "$name" in
    routed)
      routed host r1 198.19.1 198.18.0.21
      routed guest r2 198.19.2 198.18.0.22
      ip -n "$prefix-r1" route add 198.19.2.0/24 via 198.18.0.22
      ip -n "$prefix-r2" route add 198.19.1.0/24 via 198.18.0.21
      ;;
    double-nat|symmetric-nat|hole-punch)
      new_ns edge
      new_ns carrier
      wan_link carrier uplink 198.18.0.21
      link_pair host uplink 10.41.0.2/24 edge inside 10.41.0.1/24
      link_pair edge uplink 100.64.1.2/24 carrier inside 100.64.1.1/24
      ip -n "$prefix-host" route add default via 10.41.0.1
      ip -n "$prefix-edge" route add default via 100.64.1.1
      if [[ $name == hole-punch ]]; then
        wan_link guest uplink 198.18.0.22
      else
        new_ns guestnat
        wan_link guestnat uplink 198.18.0.22
        link_pair guest uplink 10.42.0.2/24 guestnat inside 10.42.0.1/24
        ip -n "$prefix-guest" route add default via 10.42.0.1
      fi
      nat edge 100.64.1.2 ordinary
      if [[ $name == symmetric-nat ]]; then
        nat carrier 198.18.0.21 symmetric
        nat guestnat 198.18.0.22 symmetric
        want=relay
      else
        nat carrier 198.18.0.21 ordinary
        if [[ $name == double-nat ]]; then
          nat guestnat 198.18.0.22 ordinary
          want='(direct_p2p|relay)'
        fi
      fi
      stun=stun:198.18.0.10:3478
      ;;
    *) wan_link host uplink 198.18.0.11; wan_link guest uplink 198.18.0.12 ;;
  esac
  case "$name" in
    stun-blocked)
      stun=stun:198.18.0.10:3478
      rule host udp 3478
      rule guest udp 3478
      ;;
    tcp-blocked)
      direct=198.18.0.11
      rule guest tcp 25570
      ;;
    race)
      direct=198.18.0.11
      # Use the unshaped band for all traffic unless the TCP filter matches.
      ns host tc qdisc add dev uplink root handle 1: prio bands 3 priomap \
        0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0
      ns host tc qdisc add dev uplink parent 1:3 handle 30: netem delay 1600ms
      ns host tc filter add dev uplink protocol ip parent 1: prio 1 flower ip_proto tcp src_port 25570 classid 1:3
      ;;
    force-tcp) direct=198.18.0.11; forced=tcp; want=direct ;;
    force-relay) direct=198.18.0.11; forced=relay; want=relay ;;
    force-ice) direct=198.18.0.11; forced=ice ;;
    loss-delay-cut)
      for side in host guest; do ns "$side" tc qdisc add dev uplink root netem delay 130ms 20ms loss 5%; done
      game_cut=1
      ;;
    legacy-guest) guest_client="${LAB_LEGACY_CLIENT_DIR:?Set LAB_LEGACY_CLIENT_DIR}" ;;
    legacy-host) host_client="${LAB_LEGACY_CLIENT_DIR:?Set LAB_LEGACY_CLIENT_DIR}" ;;
  esac

  openssl req -x509 -newkey rsa:2048 -nodes -days 1 -subj '/CN=live-ns-test' \
    -addext 'subjectAltName=IP:198.18.0.10' -keyout "$scratch/key.pem" -out "$scratch/cert.pem" >/dev/null 2>&1
  if [[ $stun ]]; then
    ns svc turnserver -n --stun-only --no-auth --no-cli --no-tls --no-dtls \
      --listening-ip=198.18.0.10 --listening-port=3478 --relay-threads=1 \
      --no-stdout-log --log-file "$output/stun.log" > "$output/stun-start.log" 2>&1 &
  fi
  ns svc env LIVE_HOST=198.18.0.10 LIVE_PORT=8080 LIVE_DB="$scratch/live.db" LIVE_P2P_STUN_SERVERS="$stun" \
    LIVE_RELAY_ENABLED=1 LIVE_RELAY_BIND=198.18.0.10 LIVE_RELAY_PUBLIC_HOST=198.18.0.10 \
    LIVE_RELAY_TLS_CERT="$scratch/cert.pem" LIVE_RELAY_TLS_KEY="$scratch/key.pem" \
    "$api_binary" > "$output/api.log" 2>&1 &
  local api_pid=$!
  for _ in $(seq 1 100); do
    ns svc curl -fsS "$api/v1/health" >/dev/null 2>&1 && break
    kill -0 "$api_pid"
    sleep .1
  done
  local host_token guest_token host_pid guest_pid
  host_token=$(identity NamespaceHost)
  guest_token=$(identity NamespaceGuest)

  ns host env LCE_NETWORK_DEVELOPER_BUILD=1 LIVE_P2P_DEBUG=1 LAB_API_URL="$api" LAB_OWNER=NamespaceHost \
    LAB_TOKEN="$host_token" LAB_READY_FILE="$scratch/host.ready" LAB_CLIENT_DIR="$host_client" \
    LAB_DIRECT_ADDRESS="$direct" NODE_EXTRA_CA_CERTS="$scratch/cert.pem" \
    node "$lab/peer.mjs" host > "$output/host.log" 2>&1 &
  host_pid=$!
  wait_path "$scratch/host.ready" "$host_pid"

  ns guest env LCE_NETWORK_DEVELOPER_BUILD=1 LIVE_P2P_DEBUG=1 LIVE_FORCE_ROUTE="$forced" LAB_API_URL="$api" \
    LAB_OWNER=NamespaceHost LAB_TOKEN="$guest_token" LAB_CLIENT_DIR="$guest_client" LAB_EXPECT_DIRECT="$direct" \
    LAB_EXPECT_RELAY=1 LAB_RELAY_CA="$scratch/cert.pem" LAB_EXPECT_CUT="$game_cut" LAB_READY_FILE="$scratch/guest.ready" \
    timeout --kill-after=5s 60s node "$lab/peer.mjs" join > "$output/guest.log" 2>&1 &
  guest_pid=$!
  if [[ $game_cut ]]; then
    wait_path "$scratch/guest.ready" "$guest_pid"
    ip -n "$prefix-host" link set uplink down
  fi
  if ! wait "$guest_pid"; then
    echo "Guest process failed in $name" >&2
    tail -n 35 "$output/guest.log" >&2
    tail -n 20 "$output/host.log" >&2
    return 1
  fi
  log_has "$output/guest.log" '"event":"game_echo_verified"'
  local route
  route=$(sed -nE 's/.*"event":"route_selected".*"route":"([a-z0-9_]+)".*/\1/p' "$output/guest.log")
  printf '%s\n' "$route" > "$output/route"
  if [[ ! $route =~ ^$want$ ]]; then
    echo "Expected route $want in $name, got $route" >&2
    tail -n 35 "$output/guest.log" >&2
    tail -n 20 "$output/host.log" >&2
    return 1
  fi
  log_has "$output/host.log" '"event":"game_socket_open","count":1'
  for _ in $(seq 1 20); do
    grep -Eq '"event":"game_socket_closed","remaining":0' "$output/host.log" && break
    sleep .15
  done
  log_has "$output/host.log" '"event":"game_socket_closed","remaining":0'
  if grep -Eq '"event":"game_socket_open","count":([2-9]|[1-9][0-9]+)' "$output/host.log"; then
    echo 'More than one upstream game socket opened.' >&2
    return 1
  fi
  if [[ $name == race || $name == tcp-blocked ]]; then
    log_has "$output/guest.log" '"event":"route_started".*"route":"direct"'
    log_has "$output/guest.log" '"event":"route_started".*"route":"direct_p2p"'
    log_has "$output/guest.log" '"event":"route_discarded".*"route":"direct"'
  fi
  if [[ $name == double-nat || $name == symmetric-nat || $name == hole-punch ]]; then
    log_has "$output/host.log" '"event":"local_candidate".*"type":"srflx"'
    if [[ $name != hole-punch ]]; then log_has "$output/guest.log" '"event":"local_candidate".*"type":"srflx"'; fi
    if [[ $route == relay ]]; then
      log_has "$output/guest.log" '"event":"negotiation_failed".*"reason":"p2p_ice_timeout"'
    else
      log_has "$output/guest.log" '"event":"selected_pair".*"(local_type|remote_type)":"(srflx|prflx)"'
    fi
  fi
  if [[ $name == lan ]]; then
    for side in host guest; do
      log_has "$output/$side.log" '"event":"ice_check".*"action":"check_succeeded"'
      log_has "$output/$side.log" '"event":"ice_check".*"action":"(pair_nominated|nominated_pair_selected)"'
      log_has "$output/$side.log" '"event":"selected_pair"'
      log_has "$output/$side.log" '"event":"datachannel_open"'
    done
  fi
  if [[ $game_cut ]]; then log_has "$output/guest.log" '"event":"game_stream_closed_after_link_cut"'; fi
  if [[ $name == stun-blocked ]]; then
    ns guest nft list table inet blocked_transport > "$output/blocked-stun.txt"
    log_has "$output/blocked-stun.txt" 'counter packets [1-9][0-9]*'
  fi
  if [[ $name == tcp-blocked ]]; then
    ns guest nft list table inet blocked_transport > "$output/blocked-tcp.txt"
    log_has "$output/blocked-tcp.txt" 'counter packets [1-9][0-9]*'
  fi
}

if (($# == 0)); then
  set -- lan routed hole-punch double-nat symmetric-nat stun-blocked tcp-blocked race force-tcp force-relay force-ice loss-delay-cut
  if [[ ${LAB_LEGACY_CLIENT_DIR:-} ]]; then set -- "$@" legacy-guest legacy-host; fi
fi
failures=0
for name in "$@"; do
  case "$name" in
    lan|routed|hole-punch|double-nat|symmetric-nat|stun-blocked|tcp-blocked|race|force-tcp|force-relay|force-ice|loss-delay-cut|legacy-guest|legacy-host) ;;
    *) echo "Unknown scenario: $name" >&2; exit 2 ;;
  esac
  printf 'Running %s\n' "$name"
  set +e
  (set -e; scenario "$name")
  status=$?
  set -e
  route=-
  if [[ -f $logdir/$name/route ]]; then route=$(cat "$logdir/$name/route"); fi
  if ((status == 0)); then
    printf '%s\tpass\t%s\n' "$name" "$route" | tee -a "$results"
  else
    printf '%s\tfail\t%s\n' "$name" "$route" | tee -a "$results"
    failures=$((failures+1))
  fi
done
test "$failures" -eq 0
