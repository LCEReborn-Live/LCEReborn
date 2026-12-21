import test from 'node:test';
import assert from 'node:assert/strict';
import { EventEmitter } from 'node:events';
import { copyFile, mkdir, mkdtemp, rm, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { pathToFileURL } from 'node:url';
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

test('missing native addon is distinguishable from opting out and host registration can recover', async t => {
  const directory = await mkdtemp(join(tmpdir(), 'lce-p2p-addon-'));
  t.after(() => rm(directory, { recursive: true, force: true }));
  for (const file of ['package.json', 'p2p-agent.js', 'rtc-stream.js', 'network-developer.js', 'ice-diagnostics.js'])
    await copyFile(new URL(`../../live/${file}`, import.meta.url), join(directory, file));
  const { startP2PHost, p2pAvailable } = await import(pathToFileURL(join(directory, 'p2p-agent.js')));
  const previous = process.env.LIVE_P2P;
  const previousDev = process.env.LCE_NETWORK_DEVELOPER_BUILD;
  process.env.LCE_NETWORK_DEVELOPER_BUILD = '1';
  delete process.env.LIVE_P2P;
  t.after(() => {
    if (previous === undefined) delete process.env.LIVE_P2P;
    else process.env.LIVE_P2P = previous;
    if (previousDev === undefined) delete process.env.LCE_NETWORK_DEVELOPER_BUILD;
    else process.env.LCE_NETWORK_DEVELOPER_BUILD = previousDev;
  });
  let registrations = 0;
  const options = {
    apiUrl: 'http://127.0.0.1', token: 'a'.repeat(64), name: 'Addon test', gamePort: 25570,
    fetchImpl: async (_url, { method, signal }) => {
      if (method === 'PUT') {
        ++registrations;
        return Response.json({ host_id: 'a'.repeat(32), lease_ms: 60000, ice_servers: [] });
      }
      if (method === 'DELETE') return Response.json({ ok: true });
      return new Promise((_, reject) => signal.addEventListener('abort', () => reject(signal.reason), { once: true }));
    }
  };
  assert.equal(await p2pAvailable(), false);
  await assert.rejects(startP2PHost(options), { code: 'p2p_addon_unavailable' });
  assert.equal(registrations, 0);
  const addon = join(directory, 'node_modules', 'node-datachannel');
  await mkdir(addon, { recursive: true });
  await writeFile(join(addon, 'package.json'), JSON.stringify({ type: 'module', exports: './index.js' }));
  await writeFile(join(addon, 'index.js'), 'export class PeerConnection {}');
  const host = await startP2PHost(options);
  t.after(() => host.stop());
  assert.equal(registrations, 1);
  process.env.LIVE_P2P = '0';
  assert.equal(await startP2PHost(options), null);
  assert.equal(registrations, 1);
});
