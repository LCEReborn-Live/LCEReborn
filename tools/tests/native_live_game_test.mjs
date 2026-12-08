import assert from 'node:assert/strict';
import { createHash, randomBytes } from 'node:crypto';
import { spawn } from 'node:child_process';
import { once } from 'node:events';
import { cp, mkdir, mkdtemp, readFile, rm, writeFile } from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import { pathToFileURL } from 'node:url';
import { setTimeout as delay } from 'node:timers/promises';

const [executable, serverCheckout, assets, resources, save, options] = process.argv.slice(2).map(p => path.resolve(p));
const { createApp } = await import(pathToFileURL(path.join(serverCheckout, 'src/server.js')));
const root = await mkdtemp(path.join(os.tmpdir(), 'native-live-game-'));
const configuredIceServers = process.env.NATIVE_LIVE_STUN_SERVERS === undefined
  ? [] : process.env.NATIVE_LIVE_STUN_SERVERS.split(',').map(value => value.trim()).filter(Boolean);
const api = createApp(path.join(root, 'fixture.db'), { p2p: { iceServers: configuredIceServers },
  relay: { bind:'127.0.0.1', publicHost:'127.0.0.1', controlPort:0, firstPort:0, lastPort:0 } });
api.listen(0,'127.0.0.1');
await once(api,'listening');
const origin = 'http://127.0.0.1:'+api.address().port;
const games = [];

async function request(method, subpath, token, data) {
  const response = await fetch(origin+'/v1'+subpath, { method,
    headers:{'content-type':'application/json', ...(token ? {authorization:'Bearer '+token}:{})},
    body: data && JSON.stringify(data) });
  assert.ok(response.ok, method+' '+subpath+' HTTP '+response.status);
  return response.json();
}

async function account(username) {
  const credentials = { username,password:randomBytes(20).toString('hex') };
  await request('POST','/accounts',null,credentials);
  const {token} = await request('POST','/sessions',null,credentials);
  const {id} = await request('GET','/me',token);
  const uuid = createHash('sha256').update('LCEReborn-Live-player-v1:'+id).digest('hex').slice(0,32);
  return { username, uuid, id:String(id), token, owner:true };
}

async function waitFor(description, check, timeout=120000) {
  const end=Date.now()+timeout;
  while (Date.now()<end) {
    for (const g of games) {
      if (g.child.exitCode!==null || g.child.signalCode)
        throw new Error(g.name+' exited: '+g.child.exitCode+' while waiting for '+description);
    }
    const value=await check();
    if (value) return value;
    await delay(300);
  }
  throw new Error('Timed out waiting for '+description);
}
const text = file => readFile(file,'utf8').catch(()=>'');

async function launch(identity,host) {
  const dir=path.join(root,identity.username);
  for (const folder of ['live','logs','saves','packs']) await mkdir(path.join(dir,folder),{recursive:true});
  if (options) {
    await mkdir(path.join(dir,'saves','options'));
    await cp(options,path.join(dir,'saves','options','options_'+identity.uuid+'.dat'));
  }
  await writeFile(path.join(dir,'saves','display.txt'),'Fullscreen = 0\nVSync = 0\n');
  await writeFile(path.join(dir,'saves','video.txt'),'RenderDistance = 4\n');
  const live=path.join(dir,'live');
  const profile = {id:identity.uuid,name:identity.username,username:identity.username,available:true,
    uuid:identity.uuid,offlineUuid:identity.uuid,mode:'live',accountId:identity.id};
  const profiles=path.join(live,'profiles.json');
  await writeFile(profiles,JSON.stringify({profiles:[profile]}));
  if (host) await cp(save,path.join(dir,'saves','games',path.basename(save)),{recursive:true});
  const child=spawn(executable, ['--language','en-GB','--username',identity.username,'--uuid',identity.uuid,'--profiles',profiles,
    '--content-dir',assets,'--resource-dir',resources,'--save-dir',path.join(dir,'saves'),
    '--packs-dir',path.join(dir,'packs'),'--log-dir',path.join(dir,'logs'),...(host?['--world',path.basename(save),'--online-world','on']:[])],
    {cwd:dir,windowsHide:true,stdio:['pipe','ignore','ignore'],
      env:{...process.env,LCE_NATIVE_LIVE_SESSION:'1',LCE_LIVE_DIR:live,LCE_PROFILE_ID:profile.id,LCE_LIVE_USER_ID:identity.id}});
  games.push({child,name:identity.username});
  child.stdin.end(JSON.stringify({version:1,localApiPort:api.address().port,route:'ice',diagnostics:true,
    packs:path.join(dir,'packs'),accounts:[identity]})+'\n');
  return {live, log:path.join(dir,'logs','latest.log')};
}

try {
  const host=await account('NativeGameHost'), guest=await account('NativeGameGuest');
  await request('POST','/friends/requests',host.token,{username:guest.username});
  await request('POST','/friends/requests/'+host.id+'/accept',guest.token,{});
  const h=await launch(host,true);
  await waitFor('host world',async()=> (await text(h.log)).includes('In '+path.basename(save)+' at '));
  console.log('Host loaded the save');
  const g=await launch(guest,false);
  const listing=await waitFor('guest directory',async()=> {
    try { return JSON.parse(await text(path.join(g.live,'directory.json'))).find(x=>x.owner===host.username); }
    catch { return false; }
  });
  await writeFile(path.join(g.live,'join.txt'),String(listing.port));
  await waitFor('guest player in world',async()=>(await text(g.log)).includes('In 127.0.0.1:'+listing.port+' at '));
  const records = (await text(path.join(g.live,'network-diagnostics.jsonl'))).trim().split('\n').map(line => JSON.parse(line));
  assert.ok(records.some(r => r.event === 'route_connected' && r.route === 'direct_p2p'));
  console.log('Second game entered the host world over the native ICE DataChannel');
} finally {
  await api.relay.shutdown();
  for (const {child} of games) {
    if (child.exitCode===null && !child.signalCode) { const exit=once(child,'exit'); child.kill(); await exit; }
  }
  api.closeAllConnections();
  await new Promise(resolve=>api.close(resolve));
  if (process.env.LCE_KEEP_TEST_GAME_DIR==='1') console.log('Test files:',root);
  else await rm(root,{recursive:true,force:true});
}
