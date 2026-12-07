// node-datachannel 0.33.7 exposes libdatachannel's process-wide logger.
// Translate known libjuice messages into fixed categories without retaining the
// original string. Its native log entries have no per-peer identifier.
const translations = [
  [/^Registering STUN entry (\d{1,3}) for candidate pair checking$/, 'pair_registered'],
  [/^STUN entry (\d{1,3}) pair matching incoming address$/, 'pair_matched'],
  [/^STUN entry (\d{1,3}): Consent expired for candidate pair$/, 'consent_expired'],
  [/^Adding new candidate pair, priority=\d+$/, 'pair_added'],
  [/^Unfreezing the new candidate pair$/, 'pair_unfrozen'],
  [/^Candidate pair check succeeded$/, 'check_succeeded'],
  [/^(?:Candidate|Chandidate) pair check failed(?: \(unrecoverable error\))?$/, 'check_failed'],
  [/^Cancelling check for (?:lower-priority|non-nominated) pair$/, 'check_cancelled'],
  [/^Triggered pair check$/, 'check_triggered'],
  [/^Sending STUN Binding request(?: .*)?$/, 'binding_request_sent'],
  [/^Received STUN Binding request$/, 'binding_request_received'],
  [/^Sending STUN Binding response$/, 'binding_response_sent'],
  [/^Received STUN Binding success response from (?:STUN )?server$/, 'stun_response_received'],
  [/^Received STUN Binding success response(?: from .*)?$/, 'binding_response_received'],
  [/^Got STUN Binding error response, code=(\d{3})$/, 'binding_error'],
  [/^Failed to send STUN Binding response$/, 'binding_response_send_failed'],
  [/^Requesting pair nomination \(controlling\)$/, 'nomination_sent'],
  [/^Pair nomination requested \(controlled\)$/, 'nomination_received'],
  [/^Got a nominated pair \((controlled|controlling)\)$/, 'pair_nominated'],
  [/^New selected and nominated pair$/, 'nominated_pair_selected'],
  [/^New selected pair$/, 'pair_selected'],
  [/^ICE role conflict(?: \(both (controlled|controlling)\))?$/, 'role_conflict'],
  [/^Switching to (controlled|controlling) role$/, 'role_changed'],
  [/^Switching roles to (controlled|controlling) as requested$/, 'role_changed'],
];

export function classifyIceLog(text) {
  const native = /^rtc::impl::IceTransport::LogCallback@\d+: juice: (?:agent\.c:\d+: )?([^\r\n]+)$/.exec(text);
  if (!native) return null;
  for (const [pattern, action] of translations) {
    const match = pattern.exec(native[1]);
    if (!match) continue;
    if (action === 'binding_error') return { action, status: Number(match[1]) };
    if (['role_conflict', 'role_changed', 'pair_nominated'].includes(action)) {
      return { action, ...(match[1] ? { ice_role: match[1] } : {}) };
    }
    return { action, ...(match[1] ? { pair_index: Number(match[1]) } : {}) };
  }
  return null;
}

const loggers = new Map();

export function trackNativeIce(native, report, reportShared = report) {
  if (typeof native.initLogger !== 'function') return () => {};
  let state = loggers.get(native);
  if (!state) {
    state = { peers: new Set(), from: 0, count: 0 };
    try {
      native.initLogger('Verbose', (_level, text) => {
        if (!state.peers.size) return;
        const event = classifyIceLog(text);
        if (!event) return;
        const now = Date.now();
        if (now - state.from >= 1000) { state.from = now; state.count = 0; }
        if (state.count++ >= 200) return;
        const peer = state.peers.values().next().value;
        // Never attribute a process-level log record to a specific negotiation
        // when more than one peer is alive.
        if (state.peers.size === 1) peer.report('ice_check', event);
        else peer.reportShared('ice_check', { ...event, scope: 'process' });
      });
    } catch { return () => {}; }
    loggers.set(native, state);
  }
  const peer = { report, reportShared };
  state.peers.add(peer);
  return () => state.peers.delete(peer);
}

// The native logger holds a libuv reference for the life of the addon. Only
// call this after the owner of the Node process has stopped all game bridges.
export function shutdownNativeIceDiagnostics() {
  for (const [native, state] of loggers) {
    state.peers.clear();
    native.cleanup?.();
  }
  loggers.clear();
}
