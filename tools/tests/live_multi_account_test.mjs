import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import http from 'node:http';
import { spawn } from 'node:child_process';
import { once } from 'node:events';
import { createHash } from 'node:crypto';

const uuid = id => createHash('sha256').update('LCEReborn-Live-player-v1:' + id).digest('hex').slice(0, 32);

for (const status of [401, 503]) test(`secondary verification HTTP ${status} preserves offline primary launch`, async t => {
  const root = await fs.mkdtemp(path.join(os.tmpdir(), 'lce-account-start-'));
  const server = http.createServer((req, res) => {
    res.writeHead(status, { 'content-type': 'application/json' });
    res.end('{}');
  });
  server.listen(0, '127.0.0.1'); await once(server, 'listening');
  const child = spawn(process.execPath, ['live/game-session.js'], { stdio: ['pipe', 'pipe', 'pipe'] });
  let output = '';
  child.stdout.on('data', data => output += data);
  child.stderr.resume();
  t.after(async () => {
    child.stdin.end();
    if (child.exitCode === null) await once(child, 'exit');
    await new Promise(resolve => server.close(resolve));
    await fs.rm(root, { recursive: true, force: true });
  });
  child.stdin.write(JSON.stringify({ directory: root, apiUrl: 'http://127.0.0.1:' + server.address().port,
    accounts: [{ id: '2', uuid: uuid(2), username: 'Player2', token: 'test-session', owner: false }] }) + '\n');
  await until(() => output.includes('ready'));
  assert.equal(await fs.readFile(path.join(root, 'accounts', uuid(2), 'auth.state'), 'utf8'),
    status === 401 ? 'expired' : 'unavailable');
  assert.equal(child.exitCode, null);
});

async function until(check) {
  for (let i = 0; i < 100; ++i) { if (await check()) return; await new Promise(r => setTimeout(r, 100)); }
  assert.fail('Timed out waiting for bridge result');
}
test('two authenticated accounts isolate social requests, achievements, scores, expiry and secrets', async t => {
  const root = await fs.mkdtemp(path.join(os.tmpdir(), 'lce-accounts-'));
  const tokens = ['a'.repeat(64), 'b'.repeat(64)];
  const calls = [], unlocked = [[], []];
  let expired = false;
  const server = http.createServer(async (req, res) => {
    let body = ''; for await (const data of req) body += data;
    const index = tokens.indexOf((req.headers.authorization || '').replace('Bearer ', ''));
    calls.push({ index, url: req.url, method: req.method, body });
    res.setHeader('content-type', 'application/json');
    if (/\/(skin|cape)$/.test(req.url)) { res.writeHead(404); return res.end('{}'); }
    if (index < 0 || (expired && index === 0)) { res.writeHead(401); return res.end('{}'); }
    let data = {};
    if (req.url === '/v1/me') data = { id: index + 1, username: 'Player' + (index + 1) };
    if (req.url === '/v1/me/achievements') {
      if (req.method === 'PUT') unlocked[index] = JSON.parse(body).unlocked;
      data = { catalog: 'lce-wiiu-v1', unlocked: unlocked[index].map(id => ({ id })) };
    }
    if (req.url === '/v1/servers') data = { servers: [] };
    if (req.url === '/v1/friends') data = { friends: [] };
    if (req.url === '/v1/friends/requests') data = { incoming: [] };
    if (req.url === '/v1/friends/requests/sent') data = { sent: [] };
    if (req.url === '/v1/game-invites') data = { invitations: [] };
    if (req.url.startsWith('/v1/leaderboards?')) data = { total: 0, rows: [] };
    res.end(JSON.stringify(data));
  });
  server.listen(0, '127.0.0.1'); await once(server, 'listening');
  const child = spawn(process.execPath, ['live/game-session.js'], { stdio: ['pipe', 'pipe', 'pipe'] });
  let output = '', errors = '';
  child.stdout.on('data', x => output += x);
  child.stderr.on('data', x => errors += x);
  t.after(async () => {
    child.stdin.end();
    if (child.exitCode === null) await once(child, 'exit');
    await new Promise(resolve => server.close(resolve));
    await fs.rm(root, { recursive: true, force: true });
  });
  child.stdin.write(JSON.stringify({ directory: root, apiUrl: 'http://127.0.0.1:' + server.address().port,
    accounts: tokens.map((token, i) => ({ token, id: String(i + 1), uuid: uuid(i + 1),
      username: 'Player' + (i + 1), owner: i === 0 })) }) + '\n');
  await until(() => output.includes('ready'));
  const directory = i => path.join(root, 'accounts', uuid(i + 1));
  for (let i = 0; i < 2; ++i) {
    await fs.writeFile(path.join(directory(i), 'achievements.txt'), String(i + 1));
    await fs.writeFile(path.join(directory(i), 'leaderboard-submit-1-1.tsv'), '0\t' + [i + 10, 2, 3, 4].join('\t'));
    await fs.writeFile(path.join(directory(i), 'social-action.tsv'), '123\tN\tFriend' + i);
  }
  await until(() => unlocked[0].includes(1) && unlocked[1].includes(2));
  assert.deepEqual(unlocked, [[1], [2]]);
  for (let i = 0; i < 2; ++i) {
    await until(() => calls.some(c => c.index === i && c.method === 'POST' && c.url === '/v1/leaderboards/traveling'));
    assert.deepEqual(JSON.parse(calls.find(c => c.index === i && c.url === '/v1/leaderboards/traveling').body).values,
      [i + 10, 2, 3, 4]);
    assert.equal(JSON.parse(calls.find(c => c.index === i && c.method === 'POST' && c.url === '/v1/friends/requests').body).username,
      'Friend' + i);
  }
  assert.ok(!calls.some(c => c.index === 1 && c.url === '/v1/servers'), 'Participant does not own relay/directory sessions');
  expired = true;
  await until(async () => (await fs.readFile(path.join(directory(0), 'auth.state'), 'utf8')).trim() === 'expired');
  assert.equal((await fs.readFile(path.join(directory(1), 'auth.state'), 'utf8')).trim(), 'ready');
  for (const token of tokens) assert.ok(!output.includes(token) && !errors.includes(token));
  for (const file of await fs.readdir(root, { recursive: true })) {
    const full = path.join(root, file);
    if ((await fs.stat(full)).isFile()) {
      const contents = await fs.readFile(full, 'utf8');
      for (const token of tokens) assert.ok(!contents.includes(token), 'No token in game files');
    }
  }
});
