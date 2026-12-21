import assert from 'node:assert/strict';
import { once } from 'node:events';
import { createRequire } from 'node:module';
import { PassThrough } from 'node:stream';
import test from 'node:test';
import { createRtcPeer } from '../../live/rtc-stream.js';
import { connectP2P } from '../../live/p2p-agent.js';
import { classifyIceLog } from '../../live/ice-diagnostics.js';
import { developerDiagnostics, developerRoute } from '../../live/network-developer.js';

test('ICE diagnostics label native checks without forwarding endpoint details', () => {
  const prefix = 'rtc::impl::IceTransport::LogCallback@391: juice: ';
  assert.deepEqual(classifyIceLog(prefix + 'Received STUN Binding success response from 192.0.2.5:54321'),
    { action: 'binding_response_received' });
  assert.deepEqual(classifyIceLog(prefix + 'agent.c:1526: Candidate pair check succeeded'), { action: 'check_succeeded' });
  assert.deepEqual(classifyIceLog(prefix + 'Received STUN Binding success response from server'),
    { action: 'stun_response_received' });
  assert.deepEqual(classifyIceLog(prefix + 'Got a nominated pair (controlled)'),
    { action: 'pair_nominated', ice_role: 'controlled' });
  assert.equal(classifyIceLog('remote SDP\n' + prefix + 'Got a nominated pair (controlled)'), null);
  assert.equal(classifyIceLog(prefix + 'Using STUN server stun.example.test'), null);
});

test('release bridge ignores inherited developer settings', t => {
  const saved = new Map();
  for (const [name, value] of Object.entries({ LCE_NETWORK_DEVELOPER_BUILD: '0', LIVE_FORCE_ROUTE: 'relay', LIVE_P2P_DEBUG: '1' })) {
    saved.set(name, process.env[name]);
    process.env[name] = value;
  }
  t.after(() => {
    for (const [name, value] of saved) {
      if (value === undefined) delete process.env[name]; else process.env[name] = value;
    }
  });
  assert.equal(developerRoute(), 'auto');
  assert.equal(developerDiagnostics(), false);
  process.env.LCE_NETWORK_DEVELOPER_BUILD = '1';
  assert.equal(developerRoute(), 'relay');
  assert.equal(developerDiagnostics(), true);
});

const LABEL = 'lcereborn-stream-v1';
const WINDOW = 256 * 1024;
const tick = () => new Promise(resolve => setImmediate(resolve));
async function settle(count = 12) { while (count-- > 0) await tick(); }

test('negotiation timeout cancels a pending factory and closes its late peer', { timeout: 2000 }, async () => {
  let finishFactory;
  let closes = 0;
  const pending = new Promise(resolve => { finishFactory = resolve; });
  const connecting = connectP2P({ apiUrl: 'http://local.test', token: 'test-token', ownerId: 1,
    capability: { version: 1, host_id: 'a'.repeat(32) }, timeoutMs: 30,
    peerFactory: () => pending,
    fetchImpl: async () => new Response(JSON.stringify({ id: 'b'.repeat(32), ice_servers: [] }), { status: 200 }) });
  await assert.rejects(connecting, /cancelled|timed out/);
  const stream = new PassThrough();
  finishFactory({ stream, ready: Promise.resolve(stream), close() { ++closes; stream.destroy(); } });
  await settle();
  assert.equal(closes, 1, 'late factory result must not leave a peer running after cancellation');
});

function fakeRtc({ maximum = 16 * 1024, falseOnSend = false, autoDrain = true } = {}) {
  const peers = [];
  let cleanupCalls = 0;
  class Channel {
    constructor(label = LABEL) {
      this.label = label;
      this.open = false;
      this.closed = false;
      this.callbacks = {};
      this.outbox = [];
      this.buffered = 0;
      this.threshold = 0;
      this.sent = [];
      this.maxBuffered = 0;
      this.autoDrain = autoDrain;
    }
    getLabel() { return this.label; }
    isOpen() { return this.open && !this.closed; }
    maxMessageSize() { return maximum; }
    bufferedAmount() { return this.buffered; }
    setBufferedAmountLowThreshold(value) { this.threshold = value; }
    onOpen(callback) { this.callbacks.open = callback; }
    onClosed(callback) { this.callbacks.closed = callback; }
    onError(callback) { this.callbacks.error = callback; }
    onMessage(callback) { this.callbacks.message = callback; }
    onBufferedAmountLow(callback) { this.callbacks.low = callback; }
    sendMessage(value) { return this.send(value); }
    sendMessageBinary(value) { return this.send(Buffer.from(value)); }
    send(value) {
      assert(this.isOpen(), 'native send must wait until open');
      const size = Buffer.byteLength(value);
      assert(size <= maximum, 'native message exceeds maximum');
      this.sent.push(value);
      this.outbox.push({ value, size });
      this.buffered += size;
      this.maxBuffered = Math.max(this.maxBuffered, this.buffered);
      if (this.autoDrain && !this.scheduled) {
        this.scheduled = true;
        setImmediate(() => { this.scheduled = false; this.drain(); });
      }
      // Like libdatachannel, false still accepts the message into the queue.
      return !falseOnSend;
    }
    drain() {
      const before = this.buffered;
      for (const item of this.outbox.splice(0)) {
        this.buffered -= item.size;
        if (!this.other?.closed) this.other?.callbacks.message?.(item.value);
      }
      if (before > this.threshold && this.buffered <= this.threshold) this.callbacks.low?.();
    }
    start() { this.open = true; this.callbacks.open?.(); }
    close() {
      if (this.closed) return;
      this.closed = true;
      this.open = false;
      setImmediate(() => {
        this.callbacks.closed?.();
        if (this.other && !this.other.closed) {
          this.other.closed = true;
          this.other.open = false;
          this.other.callbacks.closed?.();
        }
      });
    }
  }
  class PeerConnection {
    constructor(name, config) {
      this.name = name;
      this.config = config;
      this.callbacks = {};
      this.localDescriptions = [];
      this.remoteDescriptions = [];
      this.remoteCandidates = [];
      this.pair = { local: { type: 'host', transportType: 'udp', address: '192.0.2.1', port: 5000 },
        remote: { type: 'srflx', transportType: 'udp', address: '192.0.2.2', port: 5001 } };
      peers.push(this);
    }
    onLocalDescription(callback) { this.callbacks.description = callback; }
    onLocalCandidate(callback) { this.callbacks.candidate = callback; }
    onDataChannel(callback) { this.callbacks.channel = callback; }
    onStateChange(callback) { this.callbacks.state = callback; }
    createDataChannel(label, config) { this.channelConfig = config; return this.channel = new Channel(label); }
    setLocalDescription(type) { this.localDescriptions.push(type); }
    setRemoteDescription(...args) { this.remoteDescriptions.push(args); }
    addRemoteCandidate(...args) { this.remoteCandidates.push(args); }
    getSelectedCandidatePair() { return this.pair; }
    close() { this.closed = true; this.channel?.close(); }
  }
  return { PeerConnection, Channel, peers, cleanup() { cleanupCalls++; }, get cleanupCalls() { return cleanupCalls; } };
}

async function pair(options = {}) {
  const rtc = fakeRtc(options);
  const errors = [];
  const leftControls = [];
  const rightControls = [];
  const left = await createRtcPeer({ initiator: true, iceServers: ['stun:example.test:3478'], rtc,
    onSignal() {}, onError: error => errors.push(error), onControl: value => leftControls.push(value) });
  const right = await createRtcPeer({ initiator: false, rtc, onSignal() {},
    onError: error => errors.push(error), onControl: value => rightControls.push(value) });
  const [lp, rp] = rtc.peers;
  const lc = lp.channel;
  const rc = rp.channel = new rtc.Channel();
  lc.other = rc;
  rc.other = lc;
  rp.callbacks.channel(rc);
  lc.start();
  rc.start();
  await Promise.all([left.ready, right.ready]);
  await settle();
  return { left, right, lc, rc, lp, rp, rtc, errors, leftControls, rightControls,
    close() { left.close(); right.close(); } };
}

function write(stream, value) {
  return new Promise((resolve, reject) => stream.write(value, error => error ? reject(error) : resolve()));
}

async function finishBoth(p) {
  const closed = Promise.all([once(p.left.stream, 'close'), once(p.right.stream, 'close')]);
  p.left.stream.resume();
  p.right.stream.resume();
  p.left.stream.end();
  p.right.stream.end();
  await closed;
}

test('ordered byte stream splits writes to negotiated size; false send never duplicates', { timeout: 5000 }, async t => {
  const p = await pair({ maximum: 4096, falseOnSend: true });
  t.after(() => p.close());
  const received = [];
  p.right.stream.on('data', chunk => received.push(chunk));
  const first = Buffer.alloc(350 * 1024, 0x4a);
  const second = Buffer.from('last bytes');
  await write(p.left.stream, first);
  await write(p.left.stream, second);
  p.left.sendControl({ type: 'ready', value: 17 });
  await settle();
  assert.deepEqual(Buffer.concat(received), Buffer.concat([first, second]));
  const binary = p.lc.sent.filter(Buffer.isBuffer);
  assert(binary.length > 1);
  assert(binary.every(chunk => chunk.length <= 4096));
  assert.equal(binary.reduce((size, chunk) => size + chunk.length, 0), first.length + second.length);
  assert.deepEqual(p.rightControls, [{ type: 'ready', value: 17 }]);
  assert.deepEqual(p.lp.channelConfig, { unordered: false });
  assert.equal(p.lp.config.enableIceTcp, false);
  assert(p.lc.maxBuffered <= 128 * 1024);
  await finishBoth(p);
  assert.equal(p.errors.length, 0);
  assert.equal(p.rtc.cleanupCalls, 0);
});

test('paused reader bounds receive memory and backpressures sender until consumption', { timeout: 5000 }, async t => {
  const p = await pair({ falseOnSend: true });
  t.after(() => p.close());
  const input = Buffer.alloc(3 * WINDOW, 0xb4);
  let done = false;
  const sending = write(p.left.stream, input).then(() => { done = true; });
  await settle(30);
  assert.equal(p.right.stream.readableLength, WINDOW);
  assert.equal(done, false);
  assert.equal(p.lc.sent.filter(Buffer.isBuffer).reduce((sum, value) => sum + value.length, 0), WINDOW);
  const output = [];
  p.right.stream.on('data', chunk => output.push(chunk));
  await sending;
  await settle();
  assert.deepEqual(Buffer.concat(output), input);
  await finishBoth(p);
  assert.equal(p.errors.length, 0);
});

test('native queue is bounded while transport is blocked and resumes on low callback', { timeout: 5000 }, async t => {
  const p = await pair();
  t.after(() => p.close());
  p.lc.autoDrain = false;
  const output = [];
  p.right.stream.on('data', chunk => output.push(chunk));
  let done = false;
  const sending = write(p.left.stream, Buffer.alloc(400 * 1024, 0x33)).then(() => { done = true; });
  await settle();
  assert(p.lc.bufferedAmount() <= 128 * 1024);
  assert.equal(done, false);
  for (let index = 0; index < 30 && !done; ++index) { p.lc.drain(); await settle(2); }
  p.lc.drain();
  await sending;
  assert.equal(Buffer.concat(output).length, 400 * 1024);
  assert(p.lc.maxBuffered <= 128 * 1024);
  p.lc.autoDrain = true;
  await finishBoth(p);
});

test('remote candidates wait for SDP; identical descriptions and candidates are idempotent', async t => {
  const rtc = fakeRtc();
  const peer = await createRtcPeer({ initiator: false, rtc, onSignal() {} });
  t.after(() => peer.close());
  const candidate = { type: 'candidate', mid: '0', candidate: 'candidate:1 1 UDP 123 192.0.2.1 5000 typ host' };
  peer.acceptSignal(candidate);
  peer.acceptSignal(candidate);
  assert.equal(rtc.peers[0].remoteCandidates.length, 0);
  const description = { type: 'description', description_type: 'offer', sdp: 'v=0\r\n' };
  peer.acceptSignal(description);
  peer.acceptSignal(description);
  assert.deepEqual(rtc.peers[0].remoteCandidates, [[candidate.candidate, '0']]);
  assert.equal(rtc.peers[0].remoteDescriptions.length, 1);
  assert.throws(() => peer.acceptSignal({ ...description, sdp: 'v=0\r\ns=changed\r\n' }), /renegotiation/);
  await assert.rejects(peer.ready, /renegotiation/);
});

test('local signaling is normalized and async signaling failures close the peer', async () => {
  const rtc = fakeRtc();
  const signals = [];
  const peer = await createRtcPeer({ initiator: true, rtc, onSignal: value => { signals.push(value); } });
  rtc.peers[0].callbacks.description('v=0\r\n', 'Offer');
  rtc.peers[0].callbacks.candidate('candidate:1 1 udp 123 192.0.2.1 5000 typ host', '0');
  assert.equal(signals[0].description_type, 'offer');
  assert.equal(signals[1].type, 'candidate');
  peer.close();
  await assert.rejects(peer.ready, /closed/);
  const otherRtc = fakeRtc();
  const other = await createRtcPeer({ initiator: true, rtc: otherRtc,
    onSignal: async () => { throw new Error('signaling offline'); } });
  otherRtc.peers[0].callbacks.description('v=0\r\n', 'offer');
  await assert.rejects(other.ready, /signaling offline/);
});

test('FIN preserves unread bytes through native shutdown and allows half-close', { timeout: 5000 }, async t => {
  const p = await pair({ falseOnSend: true });
  t.after(() => p.close());
  const bytes = Buffer.alloc(100 * 1024, 0x5e);
  p.left.stream.resume();
  await write(p.left.stream, bytes);
  const leftFinished = once(p.left.stream, 'finish');
  p.left.stream.end();
  await leftFinished;
  await settle();
  assert.equal(p.right.stream.readableLength, bytes.length);
  assert.equal(p.right.stream.destroyed, false);
  const rightFinished = once(p.right.stream, 'finish');
  p.right.stream.end();
  await rightFinished;
  await settle();
  assert.equal(p.right.stream.destroyed, false, 'unread data must survive a graceful native close');
  p.rp.callbacks.state('disconnected');
  await settle();
  assert.equal(p.right.stream.destroyed, false, 'disconnect after FIN must preserve unread data');
  const received = [];
  const rightClosed = once(p.right.stream, 'close');
  p.right.stream.on('data', value => received.push(value));
  await rightClosed;
  assert.deepEqual(Buffer.concat(received), bytes);
  assert.equal(p.errors.length, 0);
});

test('disconnect before FIN remains a transport error', async t => {
  const p = await pair();
  t.after(() => p.close());
  const errored = once(p.right.stream, 'error');
  p.rp.callbacks.state('disconnected');
  const [error] = await errored;
  assert.match(error.message, /RTC connection disconnected/);
});

test('malformed controls, credit violations, and unexpected message types fail closed', async t => {
  for (const message of ['{', JSON.stringify({ v: 1, t: 'unknown' }),
    JSON.stringify({ v: 1, t: 'credit', bytes: WINDOW + 1 }),
    JSON.stringify({ v: 1, t: 'app', data: [] }), 42]) {
    await t.test(String(message), async () => {
      const p = await pair();
      const errored = once(p.right.stream, 'error');
      p.rc.callbacks.message(message);
      await errored;
      assert.equal(p.right.stream.destroyed, true);
      p.close();
    });
  }
  const p = await pair();
  const errored = once(p.right.stream, 'error');
  for (let index = 0; index < WINDOW / (16 * 1024) + 1; ++index) p.rc.callbacks.message(Buffer.alloc(16 * 1024));
  await errored;
  assert.equal(p.right.stream.destroyed, true);
  p.close();
});

test('wrong labels, extra channels, and relay candidates are rejected', async t => {
  await t.test('wrong label', async () => {
    const rtc = fakeRtc();
    const peer = await createRtcPeer({ initiator: false, rtc, onSignal() {} });
    rtc.peers[0].callbacks.channel(new rtc.Channel('unexpected'));
    await assert.rejects(peer.ready, /Unexpected/);
  });
  await t.test('extra channel', async () => {
    const p = await pair();
    const errored = once(p.right.stream, 'error');
    p.rp.callbacks.channel(new p.rtc.Channel());
    await errored;
    p.close();
  });
  await t.test('selected relay', async () => {
    const rtc = fakeRtc();
    const peer = await createRtcPeer({ initiator: true, rtc, onSignal() {} });
    rtc.peers[0].pair.remote.type = 'relay';
    rtc.peers[0].channel.start();
    await assert.rejects(peer.ready, /relay/);
  });
  await t.test('relayed remote candidate', async () => {
    const rtc = fakeRtc();
    const peer = await createRtcPeer({ initiator: false, rtc, onSignal() {} });
    assert.throws(() => peer.acceptSignal({ type: 'candidate', mid: '0', candidate: 'candidate:1 1 UDP 1 192.0.2.1 9 typ relay' }), /Invalid/);
    await assert.rejects(peer.ready, /Invalid/);
  });
});

test('native failure rejects pending writes and closes only this peer', { timeout: 5000 }, async t => {
  const p = await pair();
  t.after(() => p.close());
  const writing = write(p.left.stream, Buffer.alloc(2 * WINDOW));
  await settle();
  p.lc.callbacks.error('native transport error');
  await assert.rejects(writing, /native transport error/);
  await settle();
  assert.equal(p.left.stream.destroyed, true);
  assert.equal(p.rtc.cleanupCalls, 0);
  assert.equal(p.errors.filter(error => error.message === 'native transport error').length, 1);
});

test('callers ignoring write backpressure cannot grow an unbounded queue', async () => {
  const rtc = fakeRtc();
  const peer = await createRtcPeer({ initiator: true, rtc, onSignal() {} });
  const errored = once(peer.stream, 'error');
  peer.stream.write(Buffer.alloc(1024 * 1024), () => {});
  peer.stream.write(Buffer.alloc(1024 * 1024), () => {});
  assert.equal(peer.stream.write(Buffer.alloc(1), () => {}), false);
  await errored;
  await assert.rejects(peer.ready, /queue/);
});

test('invalid addon/config and excessive pre-SDP candidates fail deterministically', async () => {
  await assert.rejects(createRtcPeer({ initiator: true, onSignal() {}, rtc: {} }), /PeerConnection/);
  await assert.rejects(createRtcPeer({ initiator: true, onSignal() {}, rtc: fakeRtc(),
    iceServers: ['turn:example.test:3478'] }), /STUN/);
  const rtc = fakeRtc();
  const peer = await createRtcPeer({ initiator: false, rtc, onSignal() {} });
  for (let index = 0; index < 64; ++index) {
    peer.acceptSignal({ type: 'candidate', candidate: `candidate:${index} 1 UDP 1 192.0.2.1 ${5000 + index} typ host`, mid: '0' });
  }
  assert.throws(() => peer.acceptSignal({ type: 'candidate', candidate: 'candidate:999 1 UDP 1 192.0.2.1 6000 typ host', mid: '0' }), /Too many/);
  await assert.rejects(peer.ready, /Too many/);
});

test('a disconnected ICE notification can arrive before orderly DataChannel shutdown', async () => {
  const f = await pair();
  try {
    f.left.stream.resume();
    const received = [];
    f.right.stream.on('data', chunk => received.push(chunk));
    const finished = Promise.all([once(f.left.stream, 'close'), once(f.right.stream, 'close')]);
    const payload = Buffer.from('data queued before FIN');
    f.left.stream.end(payload);
    f.right.stream.end();
    f.rp.callbacks.state('disconnected');
    await finished;
    assert.deepEqual(Buffer.concat(received), payload);
    assert.deepEqual(f.errors, []);
  } finally { f.close(); }
});

// Opt in after installing the pinned addon: LCE_RTC_NATIVE_TEST=1 node --test ...
// Explicit loopback is a supported libjuice setting and needs no Internet or
// STUN server. It also works in runners that cannot enumerate host interfaces.
test('native node-datachannel loopback: signaling, binary transfer, application control and FIN', {
  skip: process.env.LCE_RTC_NATIVE_TEST !== '1', timeout: 15000
}, async t => {
  const require = createRequire(new URL('../../live/rtc-stream.js', import.meta.url));
  const addon = require('node-datachannel');
  const native = addon.default ?? addon;
  const rtc = { PeerConnection: class {
    constructor(name, config) { return new native.PeerConnection(name, { ...config, bindAddress: '127.0.0.1' }); }
  } };
  const peers = [];
  const waiting = [[], []];
  const errors = [];
  const control = [];
  t.after(async () => {
    peers.forEach(peer => peer.close());
    await tick();
    // Once for this isolated native test, after all peers; never per-peer.
    native.cleanup();
  });
  for (let index = 0; index < 2; ++index) {
    peers[index] = await createRtcPeer({ initiator: index === 0, rtc, iceServers: [],
      onSignal(message) {
        if (peers[1 - index]) peers[1 - index].acceptSignal(message);
        else waiting[1 - index].push(message);
      },
      onControl(message) { control.push(message); },
      onError(error) { errors.push(error); }
    });
    waiting[index].forEach(message => peers[index].acceptSignal(message));
  }
  await Promise.all(peers.map(peer => peer.ready));
  assert.equal(peers[0].selectedPair().local.transportType.toLowerCase(), 'udp');
  assert.equal(peers[0].selectedPair().local.address, '127.0.0.1');
  const input = Buffer.alloc(600 * 1024, 0xb2);
  const chunks = [];
  peers[0].stream.resume();
  peers[1].stream.on('data', chunk => chunks.push(chunk));
  peers[0].sendControl({ type: 'ready' });
  await write(peers[0].stream, input);
  const closed = Promise.all(peers.map(peer => once(peer.stream, 'close')));
  peers.forEach(peer => peer.stream.end());
  await closed;
  assert.deepEqual(Buffer.concat(chunks), input);
  assert.deepEqual(control, [{ type: 'ready' }]);
  assert.equal(errors.length, 0);
});
