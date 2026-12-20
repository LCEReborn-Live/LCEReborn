'use strict';
const screens = [$('welcome'), $('installing'), $('finished')];
const bridge = window.__TAURI__?.core;
const appWindow = window.__TAURI__?.window.getCurrentWindow();
$('appIcon').src = document.querySelector('.brand > img').src;
$('titlebar').addEventListener('mousedown', event => {
  if (event.button !== 0 || event.target !== event.currentTarget) return;
  event.preventDefault();
  appWindow?.startDragging();
});
$('minimize').onclick = () => appWindow?.minimize();
// Use the same Rust close handler as Done and the system's close shortcut.
$('close').onclick = () => bridge ? bridge.invoke('finish') : window.close();
const description = $('installing').querySelector('h2');
const complete = $('finished').querySelector('h2');
let current, busy = false, session = 0, tipTimer, fadeTimer, tipIndex = 0, confirmAction;
const operations = {
  install:   ['Installing...', 'Preparing installation', 'Installation complete!'],
  update:    ['Updating...', 'Checking for updates', 'Update complete!'],
  repair:    ['Restoring...', 'Preparing full package download', 'Restoration complete!'],
  uninstall: ['Uninstalling...', 'Checking installed files', 'Uninstall complete!']
};
let menuFocus = 'install';
function show(n) {
  $('track').dataset.screen = String(n);
  screens.forEach((section, i) => section.inert = i !== n);
}
function openOverlay(id) {
  $('track').inert = true;
  $(id).hidden = false;
  $(id).classList.add('open');
}
function dismiss() {
  for (const id of ['options', 'message']) {
    $(id).hidden = true;
    $(id).classList.remove('open');
  }
  $('track').inert = false;
  $(menuFocus).focus({preventScroll:true});
}
function promptUser(title, body, action, callback, allowBack = true) {
  $('dialogTitle').textContent = title;
  $('details').textContent = body;
  $('accept').textContent = action;
  $('back').hidden = !allowBack;
  confirmAction = callback;
  openOverlay('message');
  $(allowBack ? 'back' : 'accept').focus({preventScroll:true});
}
function updateInfo(data) {
  current = data;
  $('location').value = data.path;
  $('location').title = data.path;
  $('shortcut').closest('label').hidden = data.installed || !data.shortcut;
  $('nightly').closest('label').hidden = false;
  $('choose').hidden = data.installed;
  $('removeGame').hidden = !data.installed || !data.uninstall_requested;
  $('options').classList.toggle('managed',data.installed);
  $('installedNote').hidden = !data.installed;
  if (data.installed) {
    $('installedNote').textContent = 'Installed '+data.version+' · '+(data.version.includes('-nightly.')?'Nightly':'Stable');
  }
  $('install').disabled = $('openOptions').disabled = false;
  menuFocus = data.installed ? 'update' : 'install';
  $('welcome').classList.toggle('managed', data.installed);
  $('manage').hidden = !data.installed;
  $('install').hidden = data.installed;
  $('version').textContent = data.installed ? 'Installed ' + data.version : '';
  $('version').title = data.path;
  $('currentStatus').hidden = true;
}
async function init() {
  if (!bridge) {
    promptUser('LCEReborn Setup','Open the desktop installer to install LCEReborn.','Close',()=>window.close(),false);
    return;
  }
  try {
    const data = await bridge.invoke('settings');
    updateInfo(data);
    if (data.uninstall_requested) {
      if (data.installed) begin('uninstall');
      else promptUser('LCEReborn Setup','No installation managed by Setup was found.','Close',$('close').onclick,false);
    }
  }
  catch (e) { promptUser('Setup unavailable', String(e), 'Retry', init, false); }
}
function stopTips() { clearInterval(tipTimer); clearTimeout(fadeTimer); }
function startTips() {
  stopTips();
  activeTips = shuffledTipRotation();
  tipIndex = 0;
  $('tip').classList.remove('hide');
  labelText('tip',activeTips[0]);
  tipTimer = setInterval(()=>{
    $('tip').classList.add('hide');
    fadeTimer = setTimeout(()=>{
      if (++tipIndex === activeTips.length) {
        activeTips = shuffledTipRotation();
        tipIndex = 0;
      }
      labelText('tip', activeTips[tipIndex]);
      $('tip').classList.remove('hide');
    },200);
  },7000);
}
function progress(data) {
  const p = Math.max(0,Math.min(100,Math.round(data.percent)));
  $('fill').style.width = p + '%';
  labelText('percent',p+'%');
  document.querySelector('.bar').setAttribute('aria-valuenow',String(p));
  const transfer = data.stage === 'Downloading changed files' && data.total > 0;
  const mb = n => (n / 1000000).toFixed(1);
  labelText('status',transfer ? 'Patch  '+mb(data.done)+' / '+mb(data.total)+' MB' : data.stage);
  if (data.percent >= 99) $('cancel').disabled = true;
}
async function run(action, fullPackage = null) {
  if (busy || !current) return;
  const remove = action === 'uninstall';
  const [title, initial, success] = operations[action];
  busy = true;
  const thisRun = ++session;
  $('currentStatus').hidden = true;
  $('installing').classList.toggle('removing',remove);
  description.textContent = title;
  $('cancel').hidden = remove;
  $('cancel').disabled = false;
  $('cancel').textContent = 'Cancel';
  progress({stage:initial,percent:0});
  show(1);
  if(!remove) startTips();
  let cancelling = false;
  $('cancel').onclick = async ()=>{
    if(cancelling || !busy || remove) return;
    cancelling = true;
    $('cancel').disabled = true;
    $('cancel').textContent = 'Cancelling...';
    try {
      const accepted = await bridge.invoke('cancel');
      if(!accepted && busy && session === thisRun) {
        cancelling = false;
        $('cancel').textContent = 'Cancel';
        $('cancel').disabled = false;
      }
    }
    catch(e) {
      if(busy && session===thisRun) {
        cancelling = false;
        $('cancel').disabled = false;
        $('cancel').textContent = 'Cancel';
      }
    }
  };
  try {
    const channel = new bridge.Channel();
    channel.onmessage = data => {
      if (busy && session === thisRun && !cancelling) progress(data);
    };
    const result = await bridge.invoke('run_setup',{
      action:action === 'repair' ? {repair:fullPackage} : action === 'update' ? {channelupdate:{nightly:$('nightly').checked}} : action === 'install' && $('nightly').checked ? 'install-nightly' : action,
      expectedVersion:current.version, expectedPath:current.path,
      shortcut:action === 'install' && current.shortcut && $('shortcut').checked, onProgress:channel
    });
    if (action === 'update' && result === null) {
      show(0);
      $('currentStatus').hidden = false;
      $('currentStatus').textContent = 'Up to date';
      $('update').focus({preventScroll:true});
      return;
    }
    progress({stage:'Complete',percent:100});
    complete.textContent = success;
    $('finished').querySelector('p').textContent = remove ? 'LCEReborn was removed.' : 'LCEReborn ' + result.version + ' is ready.';
    $('installedPath').hidden = !result.path || (remove && !result.warning);
    $('installedPath').textContent = result.path || '';
    $('notice').hidden = !result.warning;
    $('notice').textContent = result.warning || '';
    show(2);
    $('done').focus({preventScroll:true});
  } catch (e) {
    show(0);
    if (String(e) !== 'Cancelled') {
      const text = String(e);
      if (action === 'update' && text.startsWith('FULL_PACKAGE_CONFIRM:')) {
        const full = JSON.parse(text.slice('FULL_PACKAGE_CONFIRM:'.length));
        promptUser('Full package required',
          'No patch chain connects your installation to '+full.tag+'.\n\nDownload the full game package ('+(full.bytes / 1000000).toFixed(1)+' MB)?\n\nSaves and unrelated files stay in place. Conflicting modified files will not be overwritten. Cancel leaves your installation unchanged.',
          'Download',()=>run('repair',full));
      } else {
        promptUser('Could not '+action,text,'Retry',()=>action === 'repair' ? run(action,fullPackage) : begin(action));
      }
    } else $(menuFocus).focus({preventScroll:true});
  } finally {
    busy = false;
    stopTips();
  }
}
function begin(action) {
  if(!current || busy || current.installed !== (action !== 'install'))return;
  menuFocus = action === 'uninstall' ? 'openOptions' : action;
  if(action === 'uninstall'){
    promptUser('Uninstall LCEReborn Live?',
      'Remove LCEReborn '+current.version+' from\n'+current.path+'\n\nSaves, additional files and changed files will be kept.',
      'Uninstall',()=>run(action));
  } else run(action);
}
$('install').onclick = () => begin('install');
$('nightly').checked = false;
$('nightly').onchange = () => { $('currentStatus').hidden = true; };
$('update').onclick = () => begin('update');
$('removeGame').onclick = () => { dismiss(); begin('uninstall'); };
$('done').onclick = $('close').onclick;
$('openOptions').onclick = ()=>{
  openOverlay('options');
  menuFocus = 'openOptions';
  $(current.installed ? 'save' : 'choose').focus({preventScroll:true});
};
$('choose').onclick = async ()=>{
  $('choose').disabled = true;
  try { updateInfo(await bridge.invoke('choose_folder')); }
  catch (e) { dismiss(); promptUser('Folder unavailable',String(e),'Options',()=>$('openOptions').click()); }
  finally { $('choose').disabled = false; }
};
$('back').onclick = $('save').onclick = dismiss;
$('accept').onclick = ()=>{const next=confirmAction; dismiss(); next();};
document.addEventListener('keydown',event=>{
  if(event.key==='Escape'){
    if(!$('options').hidden || (!$('message').hidden&&!$('back').hidden))dismiss();
    else if(busy&&!$('cancel').hidden&&!$('cancel').disabled)$('cancel').click();
  }
});
init();
