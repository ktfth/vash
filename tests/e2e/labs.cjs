const { chromium } = require('playwright-core');
const assert = require('node:assert/strict');
const base = process.argv[2];

(async () => {
  const browser = await chromium.launch({channel: 'chrome', headless: true});
  try {
    const errors = [];
    async function open(app, width) {
      const page = await browser.newPage({viewport: {width, height: 850}});
      page.setDefaultTimeout(6000);
      page.on('pageerror', err => errors.push(err.message));
      await page.addInitScript(() => {
        window.sent = [];
        class Monitor extends WebSocket {
          constructor(...args) {
            super(...args);
            if (args[0].endsWith('/ws/arena')) {
              this.addEventListener('message', ({data}) => {
                const v = new DataView(data);
                window.x = v.getUint16(9) >>> 4;
              });
            }
          }
          send(body) {
            window.sent.push(body.byteLength);
            super.send(body);
          }
        }
        window.WebSocket = Monitor;
      });
      await page.goto(base + '/' + app);
      assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
      return page;
    }
    for (const width of [390, 1366]) {
      const home = await open('', width);
      assert.deepEqual(await home.locator('nav a').evaluateAll(
        links => links.map(link => link.pathname)), ['/app', '/pulse', '/arena']);
      await home.close();
    }
    const pulse = await open('pulse', 390);
    await pulse.waitForFunction(() => +document.querySelector('#received').value >= 3);
    await pulse.selectOption('#size', '4096');
    await pulse.waitForFunction(() => sent.includes(4096));
    await pulse.click('#play');
    const count = await pulse.evaluate(() => sent.length);
    await pulse.waitForTimeout(800);
    assert.equal(await pulse.evaluate(() => sent.length), count, 'Pulse enviou durante pausa');
    await pulse.click('#play');
    await pulse.waitForFunction(n => sent.length > n, count);
    await pulse.screenshot({path:'build/pulse.png', fullPage:true});
    await pulse.close();
    const arena = await open('arena', 1366);
    const other = await open('arena', 390);
    for (const page of [arena, other])
      await page.waitForFunction(() => document.querySelector('#online').value === '2');
    const start = await arena.evaluate(() => window.x);
    const key = start < 500 ? 'ArrowRight' : 'ArrowLeft';
    await arena.keyboard.down(key);
    await other.waitForFunction(x => Math.abs(window.x - x) >= 90, start);
    await arena.keyboard.up(key);
    await arena.screenshot({path:'build/arena.png', fullPage:true});
    await other.close();
    await arena.waitForFunction(() => document.querySelector('#online').value === '1');
    assert.deepEqual(errors, []);
    console.log('Chrome OK');
  } finally { await browser.close(); }
})().catch(error => { console.error(error); process.exitCode = 1; });
