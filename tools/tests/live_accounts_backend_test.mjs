import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import { pathToFileURL } from 'node:url';
import { spawn } from 'node:child_process';
import { once } from 'node:events';
import { createHash } from 'node:crypto';

test('real backend device authorization and two accounts in one game bridge', {
  skip: !process.env.LCE_TEST_BACKEND
}, async t => {
  const { createApp } = await import(pathToFileURL(path.resolve(process.env.LCE_TEST_BACKEND, 'src/server.js')));
  const directory = await fs.mkdtemp(path.join(os.tmpdir(), 'lce-real-accounts-'));
  const api = createApp(path.join(directory, 'test.db'));
  api.listen(0, '127.0.0.1'); await once(api, 'listening');
  const base = 'http://127.0.0.1:' + api.address().port;
  let child;
  t.after(async () => {
    if (child && child.exitCode === null) { child.stdin.end(); await once(child, 'exit'); }
    await new Promise(resolve => api.close(resolve));
    await fs.rm(directory, { recursive: true, force: true });
  });
  async function call(route, token, method = 'GET', body) {
    return fetch(base + '/v1/' + route, { method, headers: {
      ...(token ? { authorization: 'Bearer ' + token } : {}),
      ...(body ? { 'content-type': 'application/json' } : {})
    }, body: body ? JSON.stringify(body) : undefined });
  }
  const accounts = [];
  for (let i = 1; i <= 2; ++i) {
    const credentials = { username: 'LocalTest' + i, password: 'Isolated test account password ' + i };
    assert.equal((await call('accounts', null, 'POST', credentials)).status, 201);
    const browser = await (await call('sessions', null, 'POST', credentials)).json();
    const device = await (await call('device/start', null, 'POST', {})).json();
    assert.equal((await call('device/token', null, 'POST', { device_code: device.device_code })).status, 202);
    assert.equal((await call('device/authorize', browser.token, 'POST', { user_code: device.user_code, allow: true })).status, 200);
    const response = await call('device/token', null, 'POST', { device_code: device.device_code });
    assert.equal(response.status, 201);
    const session = await response.json();
    const id = String(session.user.id);
    const uuid = createHash('sha256').update('LCEReborn-Live-player-v1:' + id).digest('hex').slice(0, 32);
    assert.equal(session.player_uuid, uuid);
    accounts.push({ id, uuid, token: session.token, username: session.user.username, owner: i === 1 });
  }
  const rejected = await (await call('device/start', null, 'POST', {})).json();
  await call('device/authorize', accounts[0].token, 'POST', { user_code: rejected.user_code, allow: false });
  assert.equal((await call('device/token', null, 'POST', { device_code: rejected.device_code })).status, 403);
  child = spawn(process.execPath, ['live/game-session.js'], { stdio: ['pipe', 'pipe', 'pipe'] });
  let output = ''; child.stdout.on('data', data => output += data); child.stderr.resume();
  child.stdin.write(JSON.stringify({ apiUrl: base, directory, accounts }) + '\n');
  async function until(predicate) {
    for (let attempt = 0; attempt < 100; ++attempt) {
      if (await predicate()) return;
      await new Promise(resolve => setTimeout(resolve, 100));
    }
    assert.fail('Backend bridge timed out');
  }
  await until(() => output.includes('ready'));
  for (let i = 0; i < 2; ++i) {
    const root = path.join(directory, 'accounts', accounts[i].uuid);
    await fs.writeFile(path.join(root, 'achievements.txt'), String(i));
    await fs.writeFile(path.join(root, 'leaderboard-submit-1-1.tsv'), '0\t' + [10 + i, 20, 30, 40].join('\t'));
  }
  for (let i = 0; i < 2; ++i) {
    await until(async () => {
      const remote = await (await call('me/achievements', accounts[i].token)).json();
      return remote.unlocked?.some(item => item.id === i);
    });
    const remote = await (await call('me/achievements', accounts[i].token)).json();
    assert.deepEqual(remote.unlocked.map(item => item.id), [i]);
    const scores = await (await call('leaderboards?board=traveling&filter=mine&start=1&count=1', accounts[i].token)).json();
    assert.deepEqual(scores.rows[0].values, [10 + i, 20, 30, 40]);
  }
  assert.equal((await call('sessions/current', accounts[0].token, 'DELETE')).status, 200);
  assert.equal((await call('me', accounts[0].token)).status, 401);
  assert.equal((await call('me', accounts[1].token)).status, 200);
  await until(async () => (await fs.readFile(path.join(directory, 'accounts', accounts[0].uuid, 'auth.state'), 'utf8')).trim() === 'expired');
  assert.equal((await fs.readFile(path.join(directory, 'accounts', accounts[1].uuid, 'auth.state'), 'utf8')).trim(), 'ready');
});
