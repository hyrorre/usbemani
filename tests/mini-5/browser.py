"""Exercise the UI against the C firmware with a simulated WebHID transport."""
import ctypes
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import os
import sys
from threading import Thread

from playwright.sync_api import sync_playwright, expect


firmware = ctypes.CDLL(sys.argv[1])
firmware.boot()
released = [2000] * 11
pressed = [1000 if i % 2 else 3000 for i in range(11)]


def sample(values):
    firmware.sample((ctypes.c_uint16 * 11)(*values))


def exchange(packet):
    assert len(packet) == 63
    response = (ctypes.c_uint8 * 63)()
    firmware.exchange((ctypes.c_uint8 * 63)(*packet), response)
    return [255, *response]


sample(released)
server = ThreadingHTTPServer(('127.0.0.1', 0), partial(SimpleHTTPRequestHandler, directory='web/mini-5'))
Thread(target=server.serve_forever, daemon=True).start()
with sync_playwright() as pw:
    browser = pw.chromium.launch(executable_path=os.getenv('CHROMIUM'))
    page = browser.new_page()
    errors = []
    page.on('pageerror', lambda error: errors.append(error))
    page.expose_function('exchange', exchange)
    page.add_init_script("""
      const hid = new EventTarget();
      const target = {
        async open() {},
        async close() {},
        async sendFeatureReport(id, packet) {
          if (id !== 255 || this.pending) throw Error('Unexpected or overlapping command');
          this.pending = await exchange([...packet]);
        },
        async receiveFeatureReport(id) {
          if (id !== 255 || !this.pending) throw Error('No command');
          const bytes = new Uint8Array(this.pending);
          this.pending = null;
          return new DataView(bytes.buffer);
        }
      };
      hid.requestDevice = async ({filters}) => {
        if (filters[0].vendorId !== 0x0573 || filters[0].productId !== 0x9a9b) return [];
        return [target];
      };
      Object.defineProperty(navigator, 'hid', {value:hid});
      window.unplug = () => hid.dispatchEvent(Object.assign(new Event('disconnect'), {device:target}));
    """)
    page.goto(f'http://127.0.0.1:{server.server_port}/')
    ui = page.locator
    expect(ui('#save')).to_be_disabled()
    ui('#connect').click()
    expect(ui('#message')).to_contain_text('未校正')
    ui('#calibrate').click()
    ui('#next').click()
    expect(ui('#progress span')).to_have_count(11)
    sample(pressed)
    expect(ui('#progress .done')).to_have_count(11)
    expect(ui('#next')).to_be_disabled()
    page.wait_for_function('calibration.down[0] === 3000 && calibration.down[1] === 1000')
    sample(released)
    expect(ui('#next')).to_be_enabled()
    ui('#next').click()
    expect(ui('#message')).to_contain_text('一時適用')
    ui('.key').nth(10).click()
    ui('#mapping').select_option('13')
    ui('#ap').fill('35')
    ui('#rp').fill('8')
    ui('#repeat').fill('4')
    ui('#copy').click()
    ui('.key').nth(0).click()
    expect(ui('#mapping')).to_have_value('1')
    expect(ui('#ap')).to_have_value('35')
    ui('#rapid').uncheck()
    ui('#ap').fill('5')
    expect(ui('#rp')).to_have_value('4')
    ui('#apply').click()
    expect(ui('#changes')).to_contain_text('未保存')
    ui('#save').click()
    expect(ui('#message')).to_contain_text('保存しました')
    ui('#connect').click()
    expect(ui('#status')).to_have_text('未接続')
    firmware.boot()
    sample(released)
    ui('#connect').click()
    expect(ui('#changes')).to_have_text('本体と同期済み')
    expect(ui('#rapid')).not_to_be_checked()
    ui('.key').nth(10).click()
    expect(ui('#mapping')).to_have_value('13')
    expect(ui('#repeat')).to_have_value('4')
    expect(ui('#ap')).to_have_value('35')
    expect(ui('#rp')).to_have_value('8')
    sample([2500,1500]+released[2:])
    expect(ui('#monitor .channel i').nth(0)).to_have_attribute('style', 'height: 50%;')
    expect(ui('#monitor .channel i').nth(1)).to_have_attribute('style', 'height: 50%;')
    sample(pressed)
    expect(ui('.key.on')).to_have_count(11)
    expect(ui('#reading')).to_contain_text('100%')
    sample(released)
    expect(ui('.key.on')).to_have_count(0)
    ui('#reset').click()
    ui('#read').click()
    expect(ui('#mapping')).to_have_value('13')
    page.evaluate('unplug()')
    expect(ui('#save')).to_be_disabled()
    for width in [375, 768, 900, 1280]:
        page.set_viewport_size({'width': width, 'height': 800})
        assert page.evaluate('document.documentElement.scrollWidth <= innerWidth')
    assert not errors, errors
    browser.close()
server.shutdown()
print('mini-5 browser integration passed')
