"""UI integration checks. The Tauri transport is emulated, with no filesystem or network side effects."""
from pathlib import Path
import json
import os
from playwright.sync_api import sync_playwright

ROOT = Path(__file__).resolve().parents[1]
HTML = (ROOT / 'ui' / 'index.html').as_uri()
WINDOW = json.loads((ROOT/'src-tauri/tauri.conf.json').read_text())['app']['windows'][0]
VIEWPORT = {key:WINDOW[key] for key in ('width', 'height')}
BRIDGE = r"""
window.actions=[];
const config={path:"C:/Games/LCEReborn Live",installed:false,version:null,shortcut:true};
window.__TAURI__={window:{getCurrentWindow:()=>({
    minimize: async ()=>window.actions.push('minimize'),
    startDragging: async ()=>window.actions.push('drag')
})},core:{
  Channel: class {},
  invoke: async (cmd,args={})=>{
    window.actions.push(cmd);
    if(cmd==='settings') return config;
    if(cmd==='choose_folder') return {...config,path:"D:/Games/LCEReborn Live"};
    if(cmd==='run_setup'){
      window.lastRun=args;
      args.onProgress.onmessage({percent:63,stage:args.action==='uninstall'?'Removing installed files':'Downloading game files'});
      return new Promise((resolve,reject)=>{window.done=resolve;window.fail=reject;});
    }
    if(cmd==='cancel'){window.fail('Cancelled');return true;}
    if(cmd==='finish')return true;
    throw Error('Unexpected command');
  }
}};
"""
def check_titlebar(page):
    assert WINDOW['decorations'] is False and WINDOW['maximizable'] is False
    assert page.inner_text('#titlebar').strip() == WINDOW['title']
    assert page.evaluate("document.querySelector('#appIcon').naturalWidth>0")
    assert page.evaluate("""() => {
        const b = document.querySelector('.body');
        return b.clientWidth === 568 && b.clientHeight === 330 &&
          document.querySelector('.window').scrollHeight === innerHeight - 4;
    }""")
    for selector in ['#appIcon','#titlebar span','#titlebar']:
        rect=page.locator(selector).bounding_box()
        page.mouse.click(rect['x']+rect['width']/2, rect['y']+rect['height']/2)
    page.click('#titlebar',button='right')
    page.click('#minimize')
    page.click('#close')
    assert page.evaluate('actions.slice(1)') == ['drag']*3 + ['minimize','finish']
    page.focus('#minimize')
    page.keyboard.press('Space')
    page.keyboard.press('Tab')
    page.keyboard.press('Enter')
    assert page.evaluate('actions.slice(-2)') == ['minimize','finish']

def run(browser,action):
    installed=action!='install'
    page=browser.new_page(viewport=VIEWPORT,device_scale_factor=2 if installed else 1)
    errors=[]
    page.on('pageerror',lambda exc:errors.append(str(exc)))
    page.set_default_timeout(5000)
    page.add_init_script(BRIDGE.replace('installed:false,version:null','installed:true,version:"v1.3.8"') if installed else BRIDGE)
    page.goto(HTML)
    page.wait_for_function("document.fonts.check('16px \"Launcher Mojangles\"') && nativeFontReady")
    page.wait_for_function("!document.getElementById('install').disabled")
    check_titlebar(page)
    assert page.evaluate('originalGameTips.length===73 && new Set(shuffledTipRotation()).size===73')
    assert page.evaluate("""getComputedStyle(document.querySelector('.body'),'::before').animationName==='panorama-scroll'""")
    assert page.is_visible('#install') != installed
    assert page.is_visible('#openOptions')
    assert page.is_visible('#update') == installed
    assert not page.is_visible('#removeGame') and 'Uninstall' not in page.inner_text('body')
    if installed:
        assert page.inner_text('#version')=='Installed v1.3.8'
    if action == 'uninstall':
        page.click('#openOptions')
        assert page.is_visible('#nightly') and not page.is_visible('#choose')
        page.click('#removeGame')
        assert page.is_visible('#message') and page.inner_text('#accept')=='Uninstall'
        assert 'v1.3.8' in page.inner_text('#details') and 'C:/Games' in page.inner_text('#details')
        page.keyboard.press('Escape')
        assert not page.evaluate("actions.includes('run_setup')")
        page.click('#openOptions')
        assert page.is_visible('#nightly') and not page.is_visible('#choose')
        page.click('#removeGame')
        page.click('#back')
        assert page.evaluate("document.activeElement.id==='openOptions'")
        page.click('#openOptions')
        assert page.is_visible('#nightly') and not page.is_visible('#choose')
        page.click('#removeGame')
        page.click('#accept')
        page.wait_for_function("window.lastRun && lastRun.action==='uninstall'")
        assert page.inner_text('#installing h2')=='Uninstalling...'
        assert not page.is_visible('#cancel') and not page.is_visible('.tip-box')
    elif action == 'update':
        page.click('#openOptions')
        assert page.is_visible('#nightly') and not page.is_checked('#nightly')
        page.check('#nightly')
        page.click('#save')
        page.click('#update')
        page.wait_for_function("window.lastRun && lastRun.action.channelupdate.nightly===true")
        assert page.inner_text('#installing h2')=='Updating...'
        page.evaluate("lastRun.onProgress.onmessage({percent:32,stage:'Downloading changed files',done:12000000,total:26155308})")
        assert '12.0 / 26.2 MB' in page.inner_text('#status')
        assert page.evaluate("lastRun.expectedVersion==='v1.3.8' && !lastRun.shortcut")
        assert page.is_visible('.tip-box') and page.is_visible('#cancel')
        page.click('#cancel')
        page.wait_for_selector('#track[data-screen="0"]')
        assert not page.is_visible('#removeGame') and page.is_visible('#update')
        page.click('#openOptions')
        page.uncheck('#nightly')
        page.click('#save')
        page.click('#update')
        page.evaluate('window.done(null)')
        page.wait_for_selector('#currentStatus')
        assert page.inner_text('#currentStatus')=='Up to date'
        assert not page.is_visible('#removeGame')
        page.click('#update')
        page.evaluate("window.fail('Network failure')")
        page.wait_for_selector('#message')
        assert page.inner_text('#dialogTitle')=='Could not update'
        page.click('#accept')
        page.wait_for_selector('#track[data-screen="1"]')
        assert page.evaluate("lastRun.action.channelupdate.nightly===false && lastRun.expectedPath==='C:/Games/LCEReborn Live'")
        page.evaluate("lastRun.onProgress.onmessage({percent:99,stage:'Applying update'})")
        assert page.is_disabled('#cancel')
    else:
        page.click('#openOptions')
        page.click('#minimize')
        assert page.is_visible('#options') and page.evaluate("actions.at(-1)==='minimize'")
        assert not page.is_checked('#nightly') and not page.is_visible('#removeGame')
        page.click('#choose')
        page.uncheck('#shortcut')
        page.click('#save')
        page.click('#install')
        page.wait_for_function("window.lastRun && !lastRun.shortcut && lastRun.action==='install' && lastRun.expectedPath==='D:/Games/LCEReborn Live'")
        assert page.locator('.bar').get_attribute('aria-valuenow')=='63'
        page.click('#minimize')
        assert page.evaluate("actions.at(-1)==='minimize' && !actions.includes('cancel')")
        page.wait_for_timeout(520)
        assert page.evaluate("""() => originalGameTips.every(({text})=>{
            labelText('tip',text);
            const rect = document.querySelector('.tip-box').getBoundingClientRect();
            return rect.top>document.querySelector('.bar').getBoundingClientRect().bottom &&
                rect.bottom < document.getElementById('cancel').getBoundingClientRect().top;
        })""")
        page.click('#cancel')
        page.wait_for_selector('#track[data-screen="0"]')
        page.click('#openOptions')
        page.check('#nightly')
        page.click('#save')
        page.click('#install')
        page.wait_for_function("lastRun.action==='install-nightly'")
        page.evaluate("window.fail('Network failure')")
        page.wait_for_selector('#message')
        assert page.inner_text('#details')=='Network failure'
        page.click('#accept')
        page.wait_for_selector('#track[data-screen="1"]')
    page.evaluate("window.done({version:'v1.3.9',warning:null,path:'C:/Games/LCEReborn Live'})")
    page.wait_for_selector('#track[data-screen="2"]')
    assert page.inner_text('#finished h2')=={
        'update':'Update complete!', 'install':'Installation complete!', 'uninstall':'Uninstall complete!'
    }[action]
    page.click('#done')
    assert page.evaluate("actions.at(-1)==='finish'")
    assert not errors,errors
    page.close()
if __name__=='__main__':
    with sync_playwright() as p:
        browser=p.chromium.launch(executable_path=os.environ.get('CHROMIUM'),headless=True)
        for action in ['install','update','uninstall']:
            run(browser,action)
        for installed in [True,False]:
            page=browser.new_page(viewport=VIEWPORT)
            bridge = BRIDGE.replace('shortcut:true','shortcut:true,uninstall_requested:true')
            if installed:
                bridge=bridge.replace('installed:false,version:null','installed:true,version:"v1.3.9"')
            page.add_init_script(bridge)
            page.goto(HTML)
            page.wait_for_selector('#message',timeout=4000)
            assert page.inner_text('#accept')==('Uninstall' if installed else 'Close')
            assert not page.evaluate("actions.includes('run_setup')")
            page.close()
        browser.close()
    print('Checked title bar, keyboard controls, three flows, progress, cancel, retry, tips and removal.')
