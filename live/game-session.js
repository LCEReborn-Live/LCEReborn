import fs from 'node:fs/promises';
import path from 'node:path';
import readline from 'node:readline';
import { GameBridge } from './game-bridge.js';
import { SocialBridge } from './social-bridge.js';
import { shutdownNativeIceDiagnostics } from './ice-diagnostics.js';

// One instance per launched game. The launcher sends credentials over stdin.
console.log = () => {};
export function startAccount(init) {
let bridge, directory, username, running = false, stopped = false, lastWorld = '';
let timer, leaderboardTimer, leaderboardBusy = false, leaderboardSubmissionBusy = false;
let leaderboardRetryAt = 0;
let socialTimer, socialActionTimer, social;
let nextPresence = 0, wasActive = false;

async function participantPresence() {
  if (init.owner || Date.now() < nextPresence || stopped) return;
  nextPresence = Date.now() + 15000;
  try {
    const active = (await fs.readFile(path.join(init.rootDirectory, 'active-players.txt'), 'utf8'))
      .trim().split('\n').includes(init.uuid);
    if (!active && !wasActive) return;
    let activity = '';
    try { activity = JSON.parse(await fs.readFile(path.join(init.rootDirectory, 'presence.json'), 'utf8')).activity; } catch {}
    const mini = ['battle', 'tumble', 'glide', 'build'].includes(activity);
    await social.request('/v1/presence', 'POST', {
      status: active ? (mini ? 'minigame' : 'game') : 'launcher', activity: active && mini ? activity : ''
    });
    wasActive = active;
  } catch { /* Retry without changing identity or the world's owner. */ }
}

const leaderboardBoards = ['traveling', 'mining', 'farming', 'kills'];

async function processLeaderboardRequest() {
  if (leaderboardBusy || stopped || !directory) return;
  leaderboardBusy = true;
  const requestPath = path.join(directory, 'leaderboard.request');
  let requestId = '';
  try {
    const request = (await fs.readFile(requestPath, 'utf8')).trim().split('\t');
    await fs.unlink(requestPath);
    const [id, boardText, filter, startText, countText] = request;
    requestId = id;
    const board = leaderboardBoards[Number(boardText)];
    const start = Number(startText), count = Number(countText);
    if (!/^\d+$/.test(id) || !board || !['overall', 'friends', 'mine'].includes(filter)
        || !Number.isInteger(start) || start < 1 || !Number.isInteger(count) || count < 1 || count > 50)
      throw new Error('Invalid leaderboard request');
    const url = new URL('/v1/leaderboards', bridge.apiUrl);
    url.search = new URLSearchParams({ board, filter, start: String(start), count: String(count) }).toString();
    const response = await bridge.fetchImpl(url, {
      headers: { authorization: `Bearer ${bridge.token}` }, signal: AbortSignal.timeout(10000)
    });
    const data = await response.json();
    if (!response.ok) throw new Error(`Leaderboard HTTP ${response.status}`);
    const columns = { traveling: 4, mining: 7, farming: 6, kills: 7 }[board];
    const lines = [`${id}\t${data.total}\t${data.rows.length}`];
    for (const row of data.rows) {
      if (!Number.isSafeInteger(row.rank) || typeof row.username !== 'string'
          || !/^[A-Za-z0-9_]{3,20}$/.test(row.username) || !Array.isArray(row.values)
          || row.values.length !== columns || row.values.some(value => !Number.isSafeInteger(value) || value < 0))
        throw new Error('Invalid leaderboard response');
      lines.push([row.rank, row.username, row.user_id, ...row.values].join('\t'));
    }
    const temporary = path.join(directory, 'leaderboard.response.tmp');
    await fs.writeFile(temporary, lines.join('\n') + '\n', { encoding: 'utf8', mode: 0o600 });
    await fs.rename(temporary, path.join(directory, 'leaderboard.response'));
  } catch (error) {
    if (error.code !== 'ENOENT') {
      console.error('Live leaderboard:', error.message);
      if (/^\d+$/.test(requestId)) {
        const temporary = path.join(directory, 'leaderboard.response.tmp');
        await fs.writeFile(temporary, `${requestId}\t-1\t0\n`, { encoding: 'utf8', mode: 0o600 }).catch(() => {});
        await fs.rename(temporary, path.join(directory, 'leaderboard.response')).catch(() => {});
      }
    }
  } finally { leaderboardBusy = false; }
}

async function processLeaderboardSubmissions() {
  if (leaderboardSubmissionBusy || stopped || !directory || Date.now() < leaderboardRetryAt) return;
  leaderboardSubmissionBusy = true;
  try {
  let files;
  try { files = await fs.readdir(directory); }
  catch { return; }
  for (const file of files.filter(name => /^leaderboard-submit-\d+-\d+\.tsv$/.test(name)).sort()) {
    const fullPath = path.join(directory, file);
    let rows;
    try { rows = (await fs.readFile(fullPath, 'utf8')).trim().split('\n'); }
    catch (error) { if (error.code !== 'ENOENT') console.error('Live leaderboard:', error.message); continue; }
    let complete = true;
    for (const row of rows) {
      const [boardText, ...valuesText] = row.split('\t');
      const board = leaderboardBoards[Number(boardText)];
      const values = valuesText.map(Number);
      const columns = { traveling: 4, mining: 7, farming: 6, kills: 7 }[board];
      if (!board || values.length !== columns || values.some(value => !Number.isSafeInteger(value) || value < 0)) {
        complete = false;
        break;
      }
      try {
        const response = await bridge.fetchImpl(new URL(`/v1/leaderboards/${board}`, bridge.apiUrl), {
          method: 'POST', headers: { authorization: `Bearer ${bridge.token}`, 'content-type': 'application/json' },
          body: JSON.stringify({ values }), signal: AbortSignal.timeout(10000)
        });
        if (!response.ok) throw new Error(`Leaderboard HTTP ${response.status}`);
      } catch (error) {
        console.error('Live leaderboard submit:', error.message);
        complete = false;
        break;
      }
    }
    if (complete) await fs.unlink(fullPath).catch(() => {});
    else { leaderboardRetryAt = Date.now() + 5000; break; }
  }
  } finally { leaderboardSubmissionBusy = false; }
}

async function tick() {
  if (running || stopped) return;
  running = true;
  try {
    let world;
    try { world = (await fs.readFile(path.join(init.rootDirectory, 'world.txt'), 'utf8')).trim(); }
    catch (error) { if (error.code !== 'ENOENT') throw error; world = '0'; }
    if (/^0$/.test(world) && lastWorld !== '0') {
      await bridge.setWorld(null); lastWorld = '0';
    } else {
      const match = /^1\t(\d{1,5})\t([01])(?:\t([01])\t(\d{1,2})\t(\d{1,2})\t(\d{1,2}))?$/.exec(world);
      if (match && Number(match[1]) > 0 && Number(match[1]) <= 65535 && world !== lastWorld) {
        const matchmaking = match[3] === '1' && Number(match[4]) >= 1 && Number(match[4]) <= 4
          ? { enabled: true, mini_game_id: Number(match[4]), filters: [Number(match[5]), Number(match[6])]
            .map((value, id) => ({ id, value })).filter(filter => filter.value > 0) }
          : {};
        await bridge.setWorld({ name: `${username}'s world`.slice(0, 64), port: Number(match[1]),
          private: match[2] === '1', matchmaking });
        lastWorld = world;
      }
    }
    const servers = await bridge.refresh();
    await social?.updateWorlds(servers);
    const lines = servers.filter(s => s.owner.toLowerCase() !== username.toLowerCase())
      .map(s => {
        const match = s.matchmaking?.enabled ? s.matchmaking : {};
        const filters = [0, 0];
        if (Array.isArray(match.filters)) for (const filter of match.filters)
          if (Number.isInteger(filter?.id) && filter.id >= 0 && filter.id < 2 && Number.isInteger(filter.value)) filters[filter.id] = filter.value;
        const miniGame = Number.isInteger(match.mini_game_id) ? match.mini_game_id : 0;
        return `${s.port}\t${String(s.name || s.owner).replace(/[\r\n\t]/g, ' ').slice(0, 96)}\t${miniGame}\t${match.enabled ? 1 : 0}\t${filters[0]}\t${filters[1]}`;
      }).join('\n');
    const temporary = path.join(init.rootDirectory, 'servers.tmp');
    await fs.writeFile(temporary, lines, { encoding: 'utf8', mode: 0o600 });
    await fs.rename(temporary, path.join(init.rootDirectory, 'servers.txt'));
    const directoryTemp = path.join(init.rootDirectory, 'directory.tmp');
    await fs.writeFile(directoryTemp, JSON.stringify(servers.map(({ owner, port }) => ({ owner, port }))), { encoding: 'utf8', mode: 0o600 });
    await fs.rename(directoryTemp, path.join(init.rootDirectory, 'directory.json'));
  } catch (error) { console.error('Live:', error.message); }
  finally { running = false; }
}


    if (typeof init.directory !== 'string' || typeof init.username !== 'string' || !init.username) throw new Error('Invalid initialization');
    directory = init.directory;
    username = init.username;
    bridge = new GameBridge({ apiUrl: init.apiUrl, token: init.token });
    if (init.owner) {
      void tick();
      timer = setInterval(() => void tick(), 2000);
    }
    social = new SocialBridge({ bridge, directory, worldOwner: init.owner, rootDirectory: init.rootDirectory });
    void social.refresh();
    socialTimer = setInterval(() => {
      void social.refresh();
      void social.syncAvatar();
      void social.syncAchievements();
      void participantPresence();
    }, 2000);
    socialActionTimer = setInterval(async () => {
      try {
        const revoked = await fs.readFile(path.join(init.rootDirectory, 'revoked-accounts.txt'), 'utf8');
        if (revoked.trim().split('\n').includes(init.id)) {
          await fs.writeFile(path.join(directory, 'auth.state'), 'expired', { mode: 0o600 });
          await stop(false);
          return;
        }
      } catch {}
      if (stopped) return;
      void social.processAction().catch(error => console.error('Live social action:', error.message));
      void social.refreshProfile().catch(error => console.error('Live social profile:', error.message));
    }, 200);
    leaderboardTimer = setInterval(() => {
      void processLeaderboardRequest();
      void processLeaderboardSubmissions();
    }, 150);
  const stop = async (publishAvatar = true) => {
  if (stopped) return;
  stopped = true;
  clearInterval(timer);
  clearInterval(leaderboardTimer);
  clearInterval(socialTimer);
  clearInterval(socialActionTimer);
    while (running) await new Promise(resolve => setTimeout(resolve, 50));
    while (leaderboardBusy || leaderboardSubmissionBusy) await new Promise(resolve => setTimeout(resolve, 50));
    if (publishAvatar && social) {
      await social.avatarSyncing;
      await social.syncAvatar();
    }
    await social?.close();
    await bridge?.close();
  };
  return stop;
}

const input = readline.createInterface({ input: process.stdin, crlfDelay: Infinity });
let closing = false;
const stops = [];
input.once('line', async line => {
  try {
    if (line.length > 256 * 1024) throw new Error('Initialization too large');
    const init = JSON.parse(line);
    if (!Array.isArray(init.accounts) || init.accounts.length > 64 || typeof init.directory !== 'string')
      throw new Error('Invalid initialization');
    const ids = new Set();
    let owners = 0;
    const checked = await Promise.all(init.accounts.map(async account => {
      if (!/^[0-9a-f]{32}$/.test(account.uuid) || ids.has(account.id)) throw new Error('Duplicate account');
      ids.add(account.id);
      if (account.owner && ++owners > 1) throw new Error('Multiple world owners');
      const directory = path.join(init.directory, 'accounts', account.uuid);
      await fs.mkdir(directory, { recursive: true, mode: 0o700 });
      let response, user;
      try {
        response = await fetch(new URL('/v1/me', init.apiUrl), {
          headers: { authorization: 'Bearer ' + account.token }, signal: AbortSignal.timeout(10000)
        });
        if (!response.ok && response.status !== 401 && response.status !== 403)
          throw new Error('Account verification unavailable');
        user = await response.json();
      } catch (error) {
        await fs.writeFile(path.join(directory, 'auth.state'), 'unavailable', { mode: 0o600 });
        if (account.owner) throw error;
        // An unavailable additional profile must not prevent the primary player
        // from starting or destroy the additional account's saved session.
        return null;
      }
      const valid = response.ok && String(user.id) === account.id && user.username === account.username;
      await fs.writeFile(path.join(directory, 'auth.state'), valid ? 'ready' : 'expired', { mode: 0o600 });
      if (!valid && account.owner) throw new Error('World owner must sign in again');
      if (valid) {
        for (const kind of ['skin', 'cape']) {
          try {
            const asset = await fetch(new URL('/v1/users/' + account.id + '/' + kind, init.apiUrl),
              { signal: AbortSignal.timeout(5000) });
            if (!asset.ok || !asset.headers.get('content-type')?.startsWith('image/png')) continue;
            const bytes = Buffer.from(await asset.arrayBuffer());
            if (bytes.length && bytes.length <= 512 * 1024)
              await fs.writeFile(path.join(directory, kind + '.png'), bytes, { mode: 0o600 });
          } catch { /* Cosmetics can be unavailable without invalidating the identity. */ }
        }
      }
      return valid ? { ...account, directory, rootDirectory: init.directory, apiUrl: init.apiUrl } : null;
    }));
    if (closing) return;
    for (const account of checked) if (account) stops.push(startAccount(account));
    process.stdout.write('ready\n');
  } catch { process.stderr.write('Live: session verification failed; sign in again or check connection.\n'); process.exitCode = 1; input.close(); }
});
input.on('close', async () => {
  closing = true;
  try {
    await Promise.allSettled(stops.map(stop => stop()));
  } finally {
    try { shutdownNativeIceDiagnostics(); }
    catch { console.error('Live: native network diagnostics shutdown failed'); }
  }
});
