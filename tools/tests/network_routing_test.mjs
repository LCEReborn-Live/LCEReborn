import test from 'node:test';
import assert from 'node:assert/strict';
import net from 'node:net';
import http from 'node:http';
import { once } from 'node:events';
import { startJoin } from '../../live/join-agent.js';

const listen = async server => {
  server.listen(0, '127.0.0.1');
  await once(server, 'listening');
  return server.address().port;
};

for (const forceIce of [false, true]) test(forceIce ? 'developer ICE test bypasses TCP and relay' : 'ICE wins while a published TCP route is stuck waiting for READY', { timeout: 10000 }, async () => {
  let directClosed = false;
  let directConnections = 0;
  let relayConnections = 0;
  const sockets = new Set();
  const remember = socket => {
    sockets.add(socket);
    socket.on('error', () => {});
    socket.once('close', () => sockets.delete(socket));
  };
  const direct = net.createServer(socket => {
    directConnections++;
    remember(socket);
    socket.on('data', () => {});
    socket.once('close', () => { directClosed = true; });
  });
  const game = net.createServer(socket => { remember(socket); socket.pipe(socket); });
  const relay = net.createServer(socket => { relayConnections++; remember(socket); socket.destroy(); });
  const directPort = await listen(direct);
  const gamePort = await listen(game);
  const relayPort = await listen(relay);
  const api = http.createServer((req, res) => {
    res.setHeader('content-type', 'application/json');
    if (req.url === '/v1/servers') res.end(JSON.stringify({ servers: [{
      owner: 'host', owner_id: 1, direct_ticketed: true, p2p: { version: 1, route_commit: 1, host_id: 'a'.repeat(32) },
      direct: { address: '127.0.0.1', port: directPort },
      relay: { address: '127.0.0.1', port: relayPort }
    }] }));
    else if (req.url.endsWith('/join-ticket')) res.end(JSON.stringify({ ticket: 'test-ticket' }));
    else { res.statusCode = 404; res.end('{}'); }
  });
  const apiPort = await listen(api);
  let bridge, player;
  const previousDev = process.env.LCE_NETWORK_DEVELOPER_BUILD;
  const previousRoute = process.env.LIVE_FORCE_ROUTE;
  process.env.LCE_NETWORK_DEVELOPER_BUILD = '1';
  process.env.LIVE_FORCE_ROUTE = forceIce ? 'ice' : 'auto';
  try {
    bridge = await startJoin({ apiUrl: 'http://127.0.0.1:' + apiPort, token: 'b'.repeat(64), owner: 'host',
      localPort: 0, p2pConnect: async () => {
        const stream = net.connect(gamePort, '127.0.0.1');
        remember(stream);
        await once(stream, 'connect');
        return { stream, close: () => stream.destroy() };
      } });
    player = net.connect(bridge.address().port, '127.0.0.1');
    remember(player);
    await once(player, 'connect');
    const payload = Buffer.from([0xfe, 1, 2, 3]);
    const received = once(player, 'data');
    player.write(payload);
    assert.deepEqual((await received)[0], payload);
    assert.equal(relayConnections, 0);
    if (forceIce) assert.equal(directConnections, 0);
    else {
      for (let i = 0; i < 100 && !directClosed; i++) await new Promise(r => setTimeout(r, 10));
      assert.equal(directClosed, true);
    }
  } finally {
    if (previousDev === undefined) delete process.env.LCE_NETWORK_DEVELOPER_BUILD;
    else process.env.LCE_NETWORK_DEVELOPER_BUILD = previousDev;
    if (previousRoute === undefined) delete process.env.LIVE_FORCE_ROUTE;
    else process.env.LIVE_FORCE_ROUTE = previousRoute;
    for (const socket of sockets) socket.destroy();
    if (bridge) bridge.stop();
    for (const server of [api, direct, game, relay]) { server.closeAllConnections?.(); server.close(); }
  }
});

test('relay waits for both direct failures and a late ICE peer is closed', { timeout: 10000 }, async () => {
  const sockets = new Set();
  const remember = socket => {
    sockets.add(socket);
    socket.on('error', () => {});
    socket.once('close', () => sockets.delete(socket));
  };
  let tcpClosed = false;
  let iceAborted = false;
  let lateClosed = false;
  let resolveIce;
  const late = new Promise(resolve => { resolveIce = resolve; });
  const direct = net.createServer(socket => {
    remember(socket);
    socket.once('data', () => socket.end('{"ready":false}\n'));
    socket.once('close', () => { tcpClosed = true; });
  });
  let relayBeforeDirectFailure;
  const relay = net.createServer(socket => {
    remember(socket);
    relayBeforeDirectFailure = !tcpClosed || !iceAborted;
    socket.once('data', chunk => {
      const game = chunk.subarray(chunk.indexOf(10) + 1);
      if (game.length) socket.write(game);
      socket.pipe(socket);
    });
  });
  const directPort = await listen(direct);
  const relayPort = await listen(relay);
  const api = http.createServer((req, res) => {
    res.setHeader('content-type', 'application/json');
    if (req.url === '/v1/servers') res.end(JSON.stringify({ servers: [{
      owner: 'host', owner_id: 1, direct_ticketed: true, p2p: { version: 1, route_commit: 1 },
      direct: { address: '127.0.0.1', port: directPort }, relay: { address: '127.0.0.1', port: relayPort }
    }] }));
    else res.end(JSON.stringify({ ticket: 'test-ticket' }));
  });
  const apiPort = await listen(api);
  let bridge;
  try {
    bridge = await startJoin({ apiUrl: 'http://127.0.0.1:' + apiPort, token: 'b'.repeat(64), owner: 'host',
      localPort: 0, p2pTimeoutMs: 650, p2pConnect: ({ signal }) => {
        signal.addEventListener('abort', () => { iceAborted = true; }, { once: true });
        return late;
      } });
    const player = net.connect(bridge.address().port, '127.0.0.1');
    remember(player);
    await once(player, 'connect');
    const payload = Buffer.from([0xfe, 1, 2, 3]);
    const received = once(player, 'data');
    player.write(payload);
    assert.deepEqual((await received)[0], payload);
    assert.equal(relayBeforeDirectFailure, false);
    resolveIce({ close() { lateClosed = true; } });
    await late;
    await new Promise(resolve => setImmediate(resolve));
    assert.equal(lateClosed, true);
  } finally {
    for (const socket of sockets) socket.destroy();
    if (bridge) bridge.stop();
    for (const server of [api, direct, relay]) { server.closeAllConnections?.(); server.close(); }
  }
});
