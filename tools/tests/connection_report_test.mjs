import test from 'node:test';
import assert from 'node:assert/strict';
import { EventEmitter } from 'node:events';
import { setImmediate } from 'node:timers/promises';
import { createConnectionReporter } from '../../live/connection-report.js';

test('shutdown drains an in-flight report and the final counters before resolving', async () => {
  const requests = [];
  const reporter = createConnectionReporter({ apiUrl: 'http://localhost', token: 'test',
    fetchImpl: (url, options) => new Promise((resolve, reject) => {
      requests.push({ url, body: JSON.parse(options.body), resolve, reject });
    }) });
  const guest = new EventEmitter();
  const game = new EventEmitter();
  reporter.track({ guest, game, route: 'direct_p2p', guestId: 7 });
  guest.emit('data', Buffer.from([0xfe, 1, 2]));
  game.emit('data', Buffer.alloc(17));
  let finished = false;
  const stopping = reporter.stop().then(() => { finished = true; });
  await setImmediate();
  assert.equal(finished, false);
  assert.equal(requests.length, 1);
  requests[0].resolve({ ok: true });
  await setImmediate();
  assert.equal(finished, false);
  assert.equal(requests.length, 2);
  assert.equal(requests[1].body.state, 'closed');
  assert.equal(requests[1].body.purpose, 'game');
  assert.equal(requests[1].body.bytes_up, 3);
  assert.equal(requests[1].body.bytes_down, 17);
  assert.equal(guest.listenerCount('data'), 0);
  assert.equal(game.listenerCount('data'), 0);
  assert.equal(guest.listenerCount('close'), 0);
  assert.equal(game.listenerCount('close'), 0);
  requests[1].resolve({ ok: true });
  await stopping;
  assert.equal(finished, true);
});

test('an initial monitoring failure does not discard an already queued closed report', async () => {
  let rejectFirst;
  const sent = [];
  const reporter = createConnectionReporter({ apiUrl: 'http://localhost', token: 'test',
    fetchImpl: (_url, options) => {
      sent.push(JSON.parse(options.body));
      if (sent.length === 1) return new Promise((_resolve, reject) => { rejectFirst = reject; });
      return Promise.resolve({ ok: false, status: 404 });
    } });
  const guest = new EventEmitter();
  const game = new EventEmitter();
  reporter.track({ guest, game, route: 'relay', fallbackReason: 'p2p_failed' });
  guest.emit('data', Buffer.from([0xfa, 1]));
  guest.emit('close');
  game.emit('close');
  const stopping = reporter.stop();
  rejectFirst(new Error('API temporarily offline'));
  await stopping;
  assert.equal(sent.length, 2);
  assert.equal(sent[1].state, 'closed');
  assert.equal(sent[1].purpose, 'probe');
  assert.equal(sent[1].bytes_up, 2);
  assert.equal(sent[1].fallback_reason, 'p2p_failed');
});
