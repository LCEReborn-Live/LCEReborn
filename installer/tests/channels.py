"""Check channel controls for an existing nightly installation."""
from playwright.sync_api import sync_playwright
from ui import BRIDGE, HTML, VIEWPORT

with sync_playwright() as p:
    browser = p.chromium.launch(headless=True)
    page = browser.new_page(viewport=VIEWPORT)
    page.add_init_script(BRIDGE.replace('installed:false,version:null',
        'installed:true,version:"v1.3.9-nightly.20261219.4"'))
    page.goto(HTML)
    page.click('#openOptions')
    assert page.is_visible('#nightly') and not page.is_checked('#nightly')
    page.click('#save')
    page.click('#update')
    page.wait_for_function('lastRun.action.channelupdate.nightly === false')
    page.click('#cancel')
    page.wait_for_selector('#track[data-screen="0"]')
    page.click('#openOptions')
    page.check('#nightly')
    page.click('#save')
    page.click('#update')
    page.wait_for_function('lastRun.action.channelupdate.nightly === true')
    page.reload()
    page.click('#openOptions')
    assert not page.is_checked('#nightly')
    browser.close()
print('Stable default, explicit nightly selection and restart reset passed.')
