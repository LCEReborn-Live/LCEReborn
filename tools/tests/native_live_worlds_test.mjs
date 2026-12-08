import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { randomBytes } from 'node:crypto';
import { once } from 'node:events';
import { mkdtemp, mkdir, readFile, rm, writeFile } from 'node:fs/promises';
import net from 'node:net';
import os from 'node:os';
import path from 'node:path';
import { setTimeout as delay } from 'node:timers/promises';
import { pathToFileURL } from 'node:url';
import { shutdownNativeIceDiagnostics } from '../../live/ice-diagnostics.js';

const [peerExecutable, apiCheckout] = process.argv.slice(2);
if (!peerExecutable || !apiCheckout) throw new Error('Expected native test executable and LiveAPI checkout');
const { createApp } = await import(pathToFileURL(path.resolve(apiCheckout, 'src/server.js')));
const root = await mkdtemp(path.join(os.tmpdir(), 'native-live-worlds-'));
const configuredIceServers = process.env.NATIVE_LIVE_STUN_SERVERS === undefined
  ? [] : process.env.NATIVE_LIVE_STUN_SERVERS.split(',').map(value => value.trim()).filter(Boolean);
const api = createApp(path.join(root, 'fixture.db'), {
  p2p: { iceServers: configuredIceServers },
  relay: { bind: '127.0.0.1', publicHost: '127.0.0.1', controlPort: 0, firstPort: 0, lastPort: 0 }
});
const listen = async server => { server.listen(0, '127.0.0.1'); await once(server, 'listening'); };
const children = [];
const sockets = new Set();
let joins = 0;
const game = net.createServer(socket => {
  ++joins;
  sockets.add(socket);
  socket.on('error', () => {});
  socket.once('close', () => sockets.delete(socket));
  socket.pipe(socket);
});
async function eventually(check, timeout = 15000) {
  const start = Date.now();
  while (Date.now() - start < timeout) {
    const result = await check();
    if (result) return result;
    await delay(100);
  }
  throw new Error('Timed out waiting for local fixture');
}
async function exchange(port, label) {
  const payload = Buffer.concat([Buffer.from([0xfe]), randomBytes(600000)]);
  const client = net.connect(port, '127.0.0.1');
  const received = [];
  const before = joins;
  try {
    client.on('error', () => {});
    client.on('data', bytes => received.push(bytes));
    client.write(payload);
    await eventually(() => {
      if (client.destroyed) throw new Error(label + ' socket closed before echo');
      return received.reduce((n, b) => n + b.length, 0) >= payload.length;
    }, 25000);
    assert.deepEqual(Buffer.concat(received), payload);
    assert.equal(joins, before + 1);
    console.log(label + ' exchanged ' + payload.length + ' bytes with one host connection');
  } finally { client.destroy(); }
}

try {
  await listen(api);
  await listen(game);
  const origin = 'http://127.0.0.1:' + api.address().port;
  async function account(username) {
    const body = JSON.stringify({ username, password: randomBytes(24).toString('hex') });
    const opts = { method: 'POST', headers: { 'content-type': 'application/json' }, body };
    assert.equal((await fetch(origin + '/v1/accounts', opts)).status, 201);
    const login = await fetch(origin + '/v1/sessions', opts);
    assert.equal(login.status, 201);
    return (await login.json()).token;
  }
  async function start(name, route, token) {
    const dir = path.join(root, name + route);
    await mkdir(dir);
    const child = spawn(peerExecutable, ['--peer', String(api.address().port), dir, name, route === 'fallback' ? 'auto' : route],
      { stdio: ['pipe', 'ignore', 'inherit'], windowsHide: true });
    children.push(child);
    child.stdin.end(token + '\n');
    return dir;
  }
  const hostToken = await account('NativeHost');
  const guestToken = await account('NativeGuest');
  const host = await start('NativeHost', 'auto', hostToken);
  await writeFile(path.join(host, 'world.txt'), '1\t' + game.address().port + '\t0\t1\t1\t0\t0');
  for (const route of ['ice', 'relay', 'tcp', 'auto', 'fallback']) {
    console.log('Testing route '+route);
    if (route === 'fallback') {
      const existing = (await fetch(origin+'/v1/servers',{headers:{authorization:'Bearer '+guestToken}})
        .then(r=>r.json())).servers[0];
      const refused = net.createServer(); await listen(refused);
      const port = refused.address().port; await new Promise(resolve=>refused.close(resolve));
      const published = await fetch(origin+'/v1/servers/mine',{method:'PUT',headers:{
        authorization:'Bearer '+hostToken,'content-type':'application/json'},
        body:JSON.stringify({address:'127.0.0.1',port,name:'Fallback',ticketed:true,visibility:'public',matchmaking:existing.matchmaking})});
      assert.equal(published.status,200);
      api.p2p.create = () => { throw Object.assign(new Error('Fixture signaling unavailable'),{status:503}); };
    }
    const guest = await start('NativeGuest', route, guestToken);
    const port = await eventually(async () => {
      try { return JSON.parse(await readFile(path.join(guest, 'directory.json'), 'utf8'))[0]?.port; }
      catch { return null; }
    });
    if (route === 'ice') {
      const profile = dir => path.join(dir, 'accounts', 'testprofile');
      const command = (dir,file,text) => writeFile(path.join(profile(dir),file),text);
      async function contains(dir,file,expected) {
        return eventually(async () => (await readFile(path.join(profile(dir),file),'utf8').catch(() => '')).includes(expected));
      }
      await command(guest,'social-action.tsv','1\tN\tNativeHost');
      await contains(host,'social.tsv','R\t2\tNativeGuest');
      await command(host,'social-action.tsv','2\tA\t2');
      await contains(guest,'social.tsv','F\t1\tNativeHost');
      await command(host,'social-action.tsv','3\tV\t2');
      await contains(guest,'social.tsv','I\t1\tNativeHost');
      await command(guest,'achievements.txt','1,2');
      await contains(guest,'achievements-cloud.txt','1,2');
      await command(host,'social-profile.txt','2');
      await contains(host,'social-profile.tsv','2\tok\t1,2');
      await command(guest,'leaderboard-submit-1-1.tsv','0\t10\t20\t30\t40');
      await eventually(async () => (await fetch(origin+'/v1/leaderboards?board=traveling&filter=mine&start=1&count=2',
        {headers:{authorization:'Bearer '+guestToken}}).then(r => r.json())).rows?.length === 1);
      await command(guest,'leaderboard.request','4\t0\tmine\t1\t2');
      await contains(guest,'leaderboard.response','NativeGuest\t2\t10\t20\t30\t40');
      console.log('Friend request, acceptance, invitation, achievements, profile and leaderboard passed');
    }
    await exchange(port,route);
    if (route === 'ice' && process.argv.includes('--with-legacy')) {
      const { startJoin } = await import('../../live/join-agent.js');
      process.env.LCE_NETWORK_DEVELOPER_BUILD = '1';
      process.env.LIVE_FORCE_ROUTE = 'ice';
      const oldGuest = await startJoin({apiUrl:origin, token:guestToken, owner:'NativeHost', localPort:0});
      try { await exchange(oldGuest.address().port,'previous guest to native ICE host'); }
      finally { await new Promise(resolve => oldGuest.stop(resolve)); }
      const { startP2PHost } = await import('../../live/p2p-agent.js');
      const legacyToken = await account('LegacyHost');
      const oldHost = await startP2PHost({apiUrl:origin,token:legacyToken,name:'Legacy world',
        visibility:'public',matchmaking:{enabled:true,mini_game_id:1,filters:[]},gamePort:game.address().port});
      assert.ok(oldHost);
      try {
        const oldPort = await eventually(async () => JSON.parse(await readFile(path.join(guest,'directory.json'),'utf8'))
          .find(row => row.owner === 'LegacyHost')?.port);
        await exchange(oldPort,'native guest to previous ICE host');
      } finally { await oldHost.stop(); }
    }
    await delay(250);
  }
  await writeFile(path.join(host, 'world.txt'), '0');
  await eventually(async () => {
    const r = await fetch(origin + '/v1/servers', { headers: { authorization: 'Bearer ' + guestToken } });
    return (await r.json()).servers.length === 0;
  });
} catch (error) {
  console.error('Native fixture failed:', error.message);
  throw error;
} finally {
  await api.relay.shutdown();
  for (const child of children) {
    if (child.exitCode === null && child.signalCode === null) {
      const exit = once(child, 'exit'); child.kill(); await exit;
    }
  }
  for (const socket of sockets) socket.destroy();
  game.close();
  api.closeAllConnections();
  await new Promise(resolve => api.close(resolve));
  shutdownNativeIceDiagnostics();
  if (process.env.NATIVE_LIVE_KEEP_TEST_DIR === '1') console.log('Test files: ' + root);
  else await rm(root, { recursive: true, force: true });
}
