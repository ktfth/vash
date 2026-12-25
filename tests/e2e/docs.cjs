const { chromium } = require('playwright-core');
const assert = require('node:assert/strict');

(async () => {
  const browser = await chromium.launch({ channel: 'chrome', headless: true });
  try {
    const page = await browser.newPage({
      viewport: { width: 1440, height: 900 },
      permissions: ['clipboard-read', 'clipboard-write']
    });
    page.setDefaultTimeout(4000);
    const errors = [];
    page.on('pageerror', error => errors.push(error.message));
    page.on('requestfailed', req => errors.push(req.url()));
    const response = await page.goto(process.argv[2] || 'https://vash.aldeia-viva.com.br/');
    assert.equal(response.status(), 200);
    assert.match(await page.title(), /Vash/i);
    assert.equal(await page.locator('html').getAttribute('lang'), 'pt-BR');
    const anchors = await page.evaluate(() => {
      const ids = [...document.querySelectorAll('[id]')].map(el => el.id);
      const targets = [...document.querySelectorAll('a[href^="#"]')].map(a => a.hash.slice(1));
      return {
        count: new Set(targets).size,
        missing: targets.filter(id => id && !ids.includes(id)),
        duplicates: ids.filter((id, i) => ids.indexOf(id) !== i)
      };
    });
    assert.ok(anchors.count >= 6);
    assert.deepEqual(anchors.missing, []);
    assert.deepEqual(anchors.duplicates, []);
    assert.ok(await page.locator('a[href="https://github.com/ktfth/vash"]').count());
    const demo = 'https://vash-for-real.aldeia-viva.com.br';
    for (const path of ['/', '/app', '/healthz']) {
      const link = page.locator(`a[href="${demo}${path}"]`).first();
      assert.ok(await link.isVisible(), `Link da demonstração ausente: ${path}`);
    }
    for (const width of [1440, 1024, 768, 320, 390]) {
      await page.setViewportSize({ width, height: 900 });
      await page.waitForTimeout(250);
      assert.ok(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth), String(width));
      if (width === 1440 || width === 390) {
        await page.screenshot({ path: 'build/docs-' + width + '.png' });
      }
    }
    await page.click('.menu-toggle');
    await page.click('#sidebar a[href="#websocket"]');
    await page.waitForURL('**/#websocket');
    assert.equal(await page.getAttribute('.menu-toggle', 'aria-expanded'), 'false');
    await page.setViewportSize({ width: 1440, height: 900 });
    await page.keyboard.press('Control+k');
    await page.waitForSelector('#search-input:focus');
    await page.keyboard.type('vash_connections_accepted_total');
    await page.waitForSelector('#search-results [role="option"]');
    await page.keyboard.press('Enter');
    await page.waitForURL('**/#metricas');
    await page.waitForFunction(() => {
      const y = document.querySelector('#metricas').getBoundingClientRect().top;
      return y >= 55 && y < 180;
    });
    await page.reload();
    await page.waitForTimeout(600);
    const top = (await page.locator('#metricas').boundingBox()).y;
    assert.ok(top >= 55 && top < 350, String(top));
    await page.goto('about:blank');
    await page.goto(response.url());
    const code = await page.locator('pre code').first().textContent();
    assert.match(code, /git clone https:\/\/github.com\/ktfth\/vash.git/);
    await page.getByRole('button', { name: /copiar/i }).first().click();
    assert.equal((await page.evaluate(() => navigator.clipboard.readText())).replace(/\r\n/g, '\n').trim(), code.trim());
    assert.deepEqual(errors, []);
    console.log(anchors.count + ' destinos, 5 larguras, menu, busca, âncora e cópia OK');
  } finally {
    await browser.close();
  }
})().catch(error => {
  console.error(error);
  process.exitCode = 1;
});
