import test from 'node:test';
import assert from 'node:assert/strict';
import { EventEmitter } from 'node:events';
import { GameBridge } from '../../live/game-bridge.js';

test('directory disappearance retires the listener; logout stops its established games', async () => {
  let visible = true;
  let retired = 0;
  let stopped = 0;
  const listener = new EventEmitter();
  Object.assign(listener, { address: () => ({ port: 1234 }),
    close() { ++retired; }, stop() { ++stopped; this.emit('close'); } });
  const bridge = new GameBridge({ apiUrl: 'http://localhost', token: 'a'.repeat(64),
    fetchImpl: async () => Response.json({ servers: visible ? [{ owner_id: 1,
      owner: 'Host', name: 'P2P only', p2p: { version: 1, host_id: 'test' } }] : [] }),
    joinFactory: async () => listener });
  const worlds = await bridge.refresh();
  assert.equal(worlds.length, 1, 'a P2P-only host is joinable');
  visible = false;
  assert.deepEqual(await bridge.refresh(), []);
  assert.equal(retired, 1);
  assert.equal(stopped, 0, 'temporary discovery loss must not stop existing games');
  await bridge.close();
  assert.equal(stopped, 1, 'explicit logout must also stop retired listeners');
});
