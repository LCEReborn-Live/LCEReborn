import assert from 'node:assert/strict';
import { randomBytes, timingSafeEqual } from 'node:crypto';
import { once } from 'node:events';
import { readFile, writeFile } from 'node:fs/promises';
import net from 'node:net';
import { resolve } from 'node:path';
import { pathToFileURL } from 'node:url';
import { shutdownNativeIceDiagnostics } from '../../live/ice-diagnostics.js';

const settings = process.env;
const { LAB_API_URL: apiUrl, LAB_TOKEN: token, LAB_OWNER: owner } = settings;
const role = process.argv[2];
const diagnostic = (event, values = {}) => console.log(JSON.stringify({ event, ...values }));
const client = settings.LAB_CLIENT_DIR ? pathToFileURL(resolve(settings.LAB_CLIENT_DIR) + '/') : new URL('../../', import.meta.url);
const load = file => import(new URL('live/' + file, client));

async function notifyReady() {
  if (settings.LAB_READY_FILE) await writeFile(settings.LAB_READY_FILE, 'ready\n');
}

async function waitForStop() {
  await Promise.race([once(process, 'SIGINT'), once(process, 'SIGTERM')]);
}

async function runHost() {
  const { startHost } = await load('host-agent.js');
  let connections = 0;
  const sockets = new Set();
  const game = net.createServer({ allowHalfOpen: true }, socket => {
    sockets.add(socket);
    socket.on('error', () => {});
    socket.once('close', () => {
      sockets.delete(socket);
      diagnostic('game_socket_closed', { remaining: sockets.size });
    });
    socket.pipe(socket);
    diagnostic('game_socket_open', { count: ++connections });
  });
  const listening = once(game, 'listening');
  game.listen(0, '127.0.0.1');
  await listening;
  const direct = settings.LAB_DIRECT_ADDRESS;
  const proxyPort = Number(settings.LAB_DIRECT_PORT ?? 25570);
  let staged;
  try {
    staged = await startHost({ apiUrl, token, name: 'Isolated P2P network test', visibility: 'public',
      gamePort: game.address().port, proxyPort,
      ...(direct === 'upnp' ? {} : { openPort: async () => {
        if (!direct) throw new Error('Lab has no published Direct TCP route');
        return { address: direct, port: proxyPort, leaseSeconds: 0, remove: async () => {} };
      } }),
    });
    await notifyReady();
    diagnostic('lab_host_ready');
    await waitForStop();
  } finally {
    for (const socket of sockets) socket.destroy();
    await staged?.stop();
    game.close();
  }
}

async function getListing() {
  const until = Date.now() + 15000;
  let reason = 'world_not_visible';
  while (Date.now() < until) {
    try {
      const response = await fetch(new URL('/v1/servers', apiUrl), {
        headers: { Authorization: 'Bearer ' + token }, signal: AbortSignal.timeout(2500),
      });
      if (response.ok) {
        const { servers } = await response.json();
        const listing = servers.find(row => row.owner === owner);
        if (listing?.p2p?.version === 1 && (!settings.LAB_EXPECT_DIRECT || listing.direct) &&
            (!settings.LAB_EXPECT_RELAY || listing.relay)) return listing;
      } else {
        reason = 'http_' + response.status;
      }
    } catch { reason = 'directory_unreachable'; }
    await new Promise(resolveDelay => setTimeout(resolveDelay, 200));
  }
  throw new Error(reason);
}

async function runJoin() {
  const { startJoin } = await load('join-agent.js');
  await getListing();
  const ca = settings.LAB_RELAY_CA ? await readFile(settings.LAB_RELAY_CA) : undefined;
  const bridge = await startJoin({ apiUrl, token, owner, localPort: 0, ca });
  const player = net.connect(bridge.address().port, '127.0.0.1');
  player.on('error', () => {});
  try {
    await once(player, 'connect', { signal: AbortSignal.timeout(5000) });
    const payload = randomBytes(Number(settings.LAB_PAYLOAD_BYTES ?? 262144));
    payload[0] = 0xfe;
    const chunks = [];
    let received = 0;
    const echoed = new Promise((resolveEcho, reject) => {
      const closed = () => reject(new Error('game_stream_closed_early'));
      player.once('close', closed);
      player.on('data', chunk => {
        received += chunk.length;
        chunks.push(chunk);
        if (received >= payload.length) {
          player.removeListener('close', closed);
          resolveEcho(Buffer.concat(chunks, received));
        }
      });
    });
    player.setTimeout(28000, () => player.destroy(new Error('game_echo_timeout')));
    player.write(payload);
    const answer = await echoed;
    assert.ok(answer.length === payload.length && timingSafeEqual(answer, payload), 'game payload changed');
    diagnostic('game_echo_verified', { bytes: received });
    await notifyReady();
    if (settings.LAB_EXPECT_CUT) {
      player.setTimeout(0);
      await once(player, 'close', { signal: AbortSignal.timeout(48000) });
      diagnostic('game_stream_closed_after_link_cut');
    }
  } finally {
    player.destroy();
    await new Promise(resolveStop => bridge.stop(resolveStop));
  }
}

try {
  if (!/^https?:\/\//.test(apiUrl ?? '') || !/^[a-f0-9]{64}$/.test(token ?? '') || !/^[A-Za-z0-9_]{3,20}$/.test(owner ?? '')) {
    throw new Error('invalid_lab_settings');
  }
  if (role === 'host') await runHost();
  else if (role === 'join') await runJoin();
  else throw new Error('invalid_lab_role');
} catch (error) {
  // Errors may contain endpoint addresses or response strings.
  diagnostic('lab_failed', { category: error.code === 'ABORT_ERR' ? 'deadline' : 'peer_error' });
  process.exitCode = 1;
} finally {
  shutdownNativeIceDiagnostics();
}
