/* eslint-disable no-console, import/no-extraneous-dependencies, no-underscore-dangle, no-await-in-loop, no-plusplus, max-len, prefer-template, no-mixed-operators */
// Real-browser verification for CollapseGroup handoff ordering.
//
// Builds example/group-demo-entry.js with the local webpack config, drives the
// installed Google Chrome via puppeteer-core (no browser download), and checks
// the mandated invariant visually + numerically: while the old panel height
// has not reached zero, the new panel content is not in the DOM; the handoff
// happens only after a measured zero. Also exercises rapid A->B->C,
// close-and-reopen state preservation, reorder identity, delete/re-add and a
// two-layer concurrent switch.
//
// Run: npm run test:group:browser  (requires: npm i -D puppeteer-core)

const path = require('path');
const fs = require('fs');
const {execFileSync} = require('child_process');


const REPO = path.resolve(__dirname, '..');
const DIST = path.join(REPO, 'test', '.browser-dist');
const EVIDENCE_DIR = path.join(REPO, 'test', '.evidence');

const CHROME_CANDIDATES = [
  process.env.CHROME_PATH,
  '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome',
  '/Applications/Chromium.app/Contents/MacOS/Chromium',
  '/usr/bin/google-chrome',
  '/usr/bin/chromium',
  '/usr/bin/chromium-browser'
].filter(Boolean);

const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));

const results = [];
function check(name, cond, detail) {
  results.push({name, ok: Boolean(cond), detail: detail || ''});
  console.log(`${cond ? 'PASS' : 'FAIL'}  ${name}${detail ? `  ::  ${detail}` : ''}`);
}

function buildDemoBundle() {
  fs.mkdirSync(DIST, {recursive: true});
  const cli = path.join(REPO, 'node_modules', 'webpack-cli', 'bin', 'cli.js');
  const args = fs.existsSync(cli)
    ? [cli, '--config', path.join(REPO, 'webpack', 'group-demo.config.js')]
    : [path.join(REPO, 'node_modules', 'webpack', 'bin', 'webpack.js'), '--config', path.join(REPO, 'webpack', 'group-demo.config.js')];
  // webpack 5.5 defaults to the md4 hash, which OpenSSL 3 (Node >= 17) removed
  // from the default provider. The dedicated demo config also pins
  // hashFunction, but the legacy flag covers any other md4 use in plugins.
  const env = {...process.env, NODE_ENV: 'development'};
  const nodeMajor = Number(process.versions.node.split('.')[0]);
  if (nodeMajor >= 17 && !/openssl-legacy-provider/.test(env.NODE_OPTIONS || '')) {
    env.NODE_OPTIONS = `${env.NODE_OPTIONS || ''} --openssl-legacy-provider`.trim();
  }
  console.log('Building group demo bundle...');
  execFileSync(process.execPath, args, {cwd: REPO, stdio: 'inherit', env});
}

async function main() {
  fs.mkdirSync(EVIDENCE_DIR, {recursive: true});

  let puppeteer;
  try {
    puppeteer = require('puppeteer-core');
  } catch (err) {
    console.error('puppeteer-core is required for the browser check. Install it with:');
    console.error('  npm install --save-dev puppeteer-core');
    console.error(`(original error: ${err.message})`);
    process.exit(2);
  }

  const chromePath = CHROME_CANDIDATES.find(p => {
    try {
      return fs.existsSync(p);
    } catch (e) {
      return false;
    }
  });
  if (!chromePath) {
    console.error('No Chrome/Chromium executable found. Set CHROME_PATH to a browser binary.');
    process.exit(2);
  }
  console.log(`Using browser: ${chromePath}`);

  buildDemoBundle();

  // A repo-local profile avoids collisions with puppeteer's shared temp
  // profile dirs (and keeps all browser artifacts inside the workspace).
  const profileDir = path.join(EVIDENCE_DIR, 'chrome-profile');
  fs.mkdirSync(profileDir, {recursive: true});

  const browser = await puppeteer.launch({
    executablePath: chromePath,
    headless: 'new',
    userDataDir: profileDir,
    protocolTimeout: 60000,
    args: [
      '--no-sandbox',
      '--disable-setuid-sandbox',
      '--disable-gpu',
      '--disable-dev-shm-usage',
      '--no-first-run',
      '--no-default-browser-check',
      '--disable-extensions',
      '--disable-background-networking',
      '--disable-sync',
      '--disable-default-apps',
      '--disable-translate',
      '--mute-audio',
      '--hide-scrollbars'
    ],
    dumpio: false
  });

  const page = await browser.newPage();
  await page.setViewport({width: 1280, height: 900});
  const pageErrors = [];
  page.on('pageerror', err => pageErrors.push(String(err && err.message || err)));
  page.on('console', msg => {
    if (msg.type() === 'error') {
      pageErrors.push(`console.error: ${msg.text()}`);
    }
  });

  const report = [];
  const log = line => {
    console.log(line);
    report.push(line);
  };

  try {
    const fileUrl = `file://${path.join(DIST, 'index.html')}`;
    await page.goto(fileUrl, {waitUntil: 'load', timeout: 30000});
    await page.waitForFunction('window.__groupDemo && window.__groupDemo.ready === true', {timeout: 20000});
    await sleep(300);

    // --- Check 0: initial active item shown directly at auto height -------
    const initial = await page.evaluate(() => window.__groupDemo.snapshot());
    check('initial mount shows A directly at height auto', initial.mountedKey === 'A' && initial.styleHeight === 'auto' && initial.clientHeight > 100,
      JSON.stringify(initial));

    // --- Check 1 (mandated): gate while height is non-zero ---------------
    const openHeight = initial.clientHeight;

    await page.evaluate(() => {
      const root = document.querySelector('.GroupDemo:not(.GroupDemo--two-layer)');
      const rec = {records: [], running: true, start: performance.now(), tagSeq: 0};
      window.__gateRec = rec;
      const tick = () => {
        if (!rec.running) {
          return;
        }
        const collapse = root.querySelector('.GroupDemo--collapse');
        const panelEl = root.querySelector('[data-group-panel]');
        if (collapse) {
          if (!collapse.__gateTag) {
            collapse.__gateTag = ++rec.tagSeq;
          }
          rec.records.push({
            dt: Math.round(performance.now() - rec.start),
            tag: collapse.__gateTag,
            h: Math.round(collapse.clientHeight * 10) / 10,
            style: collapse.style.height,
            panel: panelEl ? panelEl.getAttribute('data-group-panel') : null
          });
        }
        requestAnimationFrame(tick);
      };
      requestAnimationFrame(tick);
    });

    await page.evaluate(() => window.__groupDemo.go('B'));

    // Capture a mid-close screenshot around half height.
    let shotTaken = false;
    const shotStart = Date.now();
    while (Date.now() - shotStart < 1600 && !shotTaken) {
      const h = await page.evaluate(() => {
        const root = document.querySelector('.GroupDemo:not(.GroupDemo--two-layer)');
        const c = root.querySelector('.GroupDemo--collapse');
        return c ? c.clientHeight : 0;
      });
      if (h > openHeight * 0.35 && h < openHeight * 0.7) {
        await page.screenshot({path: path.join(EVIDENCE_DIR, 'group-gate-mid-close.png')});
        shotTaken = true;
        log(`screenshot captured at mid-close height ${Math.round(h)}px -> test/.evidence/group-gate-mid-close.png`);
      }
      await sleep(25);
    }
    check('mid-close screenshot captured while height was between 35% and 70%', shotTaken);

    await page.waitForFunction(
      () => {
        const s = window.__groupDemo.snapshot();
        return s.mountedKey === 'B' && s.styleHeight === 'auto';
      },
      {timeout: 8000}
    );
    await sleep(200);

    const gate = await page.evaluate(() => {
      window.__gateRec.running = false;
      return window.__gateRec.records;
    });

    const firstTag = gate.length ? gate[0].tag : null;
    const aRecords = gate.filter(r => r.tag === firstTag);
    const lastARecord = aRecords[aRecords.length - 1];
    const firstB = gate.find(r => r.panel === 'B');
    const midSamples = aRecords.filter(r => r.h > 40);
    const gateViolations = gate.filter(r => r.panel === 'B' && r.tag === firstTag);
    log(`gate records: total=${gate.length} A-frames=${aRecords.length} A maxH=${Math.max(...aRecords.map(r => r.h)).toFixed(1)} `
      + `lastA=${lastARecord ? `${lastARecord.h}px @${lastARecord.dt}ms` : 'n/a'} `
      + `firstB=${firstB ? `${firstB.h}px @${firstB.dt}ms tag=${firstB.tag}` : 'none'} midFrames(h>40)=${midSamples.length}`);

    check('A visibly animates from full height (frames above 40px)', midSamples.length >= 5, `${midSamples.length} mid frames`);
    check('A reaches ~zero before its node is handed over', lastARecord && lastARecord.h <= 6, `last A frame h=${lastARecord ? lastARecord.h : 'n/a'}`);
    check('B first appears only after A reached zero (no same-node overlap)',
      Boolean(firstB && lastARecord && firstB.dt >= lastARecord.dt - 2 && gateViolations.length === 0),
      `firstB dt=${firstB ? firstB.dt : 'n/a'}, lastA dt=${lastARecord ? lastARecord.dt : 'n/a'}`);

    // Callback log must show A closed rest before B events.
    const logText = await page.evaluate(() => document.querySelector('[data-group-log]').innerText);
    const aCloseIdx = logText.indexOf('item:A rest') !== -1 ? logText.indexOf('isFullyClosed', logText.indexOf('item:A rest')) : -1;
    const bRestIdx = logText.indexOf('item:B rest');
    check('callback log records A closed rest', logText.includes('item:A') && logText.includes('rest') && /isFullyClosed/.test(logText), logText.split('\n').slice(0, 6).join(' | '));
    check('A closed callback precedes B rest in the log', aCloseIdx !== -1 && bRestIdx !== -1 && aCloseIdx < bRestIdx, `aClose=${aCloseIdx} bRest=${bRestIdx}`);

    // --- Check 2: rapid A->B->C, B must never mount (counter delta) --------
    await page.evaluate(() => window.__groupDemo.go('A'));
    await page.waitForFunction(() => {
      const s = window.__groupDemo.snapshot();
      return s.mountedKey === 'A' && s.styleHeight === 'auto';
    }, {timeout: 8000});
    await sleep(150);
    const beforeRapid = await page.evaluate(() => window.__groupDemo.counters());
    await page.evaluate(() => window.__groupDemo.rapidABC());
    await page.waitForFunction(() => {
      const s = window.__groupDemo.snapshot();
      return s.mountedKey === 'C' && s.styleHeight === 'auto';
    }, {timeout: 10000});
    await sleep(200);
    const afterRapid = await page.evaluate(() => window.__groupDemo.counters());
    check('rapid A->B->C: B has zero new mounts', afterRapid.B.mount - beforeRapid.B.mount === 0,
      `B mount delta=${afterRapid.B.mount - beforeRapid.B.mount}`);
    check('rapid A->B->C: C mounts exactly once', afterRapid.C.mount - beforeRapid.C.mount === 1,
      `C mount delta=${afterRapid.C.mount - beforeRapid.C.mount}`);
    check('rapid A->B->C: A unmounts exactly once after real close', afterRapid.A.unmount - beforeRapid.A.unmount === 1,
      `A unmount delta=${afterRapid.A.unmount - beforeRapid.A.unmount}`);
    const rapidSnap = await page.evaluate(() => window.__groupDemo.snapshot());
    check('rapid sequence ends on C', rapidSnap.mountedKey === 'C', JSON.stringify(rapidSnap));

    // --- Check 3: close-then-reopen A preserves input + instance ----------
    await page.evaluate(() => window.__groupDemo.go('A'));
    await page.waitForFunction(() => {
      const s = window.__groupDemo.snapshot();
      return s.mountedKey === 'A' && s.styleHeight === 'auto';
    }, {timeout: 8000});
    await sleep(150);
    await page.type('.GroupDemo:not(.GroupDemo--two-layer) [data-group-panel="A"] .GroupDemo--input', 'browser-keeps-me');
    const instBefore = await page.evaluate(() => document.querySelector('.GroupDemo:not(.GroupDemo--two-layer) [data-group-panel="A"]').getAttribute('data-instance-id'));
    const countersBeforeReopen = await page.evaluate(() => window.__groupDemo.counters());

    await page.evaluate(() => window.__groupDemo.go('B'));
    const midStart = Date.now();
    let reopened = false;
    while (Date.now() - midStart < 1200 && !reopened) {
      const h = await page.evaluate(() => {
        const root = document.querySelector('.GroupDemo:not(.GroupDemo--two-layer)');
        const c = root.querySelector('.GroupDemo--collapse');
        return c ? c.clientHeight : 0;
      });
      if (h > 120 && h < openHeight - 120) {
        await page.evaluate(() => window.__groupDemo.go('A'));
        reopened = true;
      }
      await sleep(30);
    }
    check('reopen was triggered during A mid-close', reopened);
    await page.waitForFunction(() => {
      const s = window.__groupDemo.snapshot();
      return s.mountedKey === 'A' && s.styleHeight === 'auto';
    }, {timeout: 8000});
    await sleep(200);
    const inputValue = await page.evaluate(() => document.querySelector('.GroupDemo:not(.GroupDemo--two-layer) [data-group-panel="A"] .GroupDemo--input').value);
    const instAfter = await page.evaluate(() => document.querySelector('.GroupDemo:not(.GroupDemo--two-layer) [data-group-panel="A"]').getAttribute('data-instance-id'));
    const countersAfterReopen = await page.evaluate(() => window.__groupDemo.counters());
    check('reopened A keeps typed input value', inputValue === 'browser-keeps-me', `value="${inputValue}"`);
    check('reopened A keeps the same panel instance id', instBefore === instAfter, `${instBefore} -> ${instAfter}`);
    check('reopen did not remount A', countersAfterReopen.A.mount === countersBeforeReopen.A.mount,
      `A mount ${countersBeforeReopen.A.mount} -> ${countersAfterReopen.A.mount}`);

    // --- Check 4: reorder keeps identity -----------------------------------
    const instAReorderBefore = await page.evaluate(() => document.querySelector('.GroupDemo:not(.GroupDemo--two-layer) [data-group-panel="A"]').getAttribute('data-instance-id'));
    await page.click('[data-group-action="reorder"]');
    await sleep(400);
    const instAReorderAfter = await page.evaluate(() => document.querySelector('.GroupDemo:not(.GroupDemo--two-layer) [data-group-panel="A"]').getAttribute('data-instance-id'));
    check('reorder does not remount active A', instAReorderBefore === instAReorderAfter, `${instAReorderBefore} == ${instAReorderAfter}`);

    // --- Check 5: delete A then re-add (new instance) ----------------------
    const countersBeforeDelete = await page.evaluate(() => window.__groupDemo.counters());
    await page.click('[data-group-action="remove-a"]');
    await page.waitForFunction(() => !document.querySelector('.GroupDemo:not(.GroupDemo--two-layer) [data-group-panel="A"]'), {timeout: 3000});
    await sleep(300);
    const countersAfterDelete = await page.evaluate(() => window.__groupDemo.counters());
    check('deleting current A unmounts its instance', countersAfterDelete.A.unmount - countersBeforeDelete.A.unmount === 1,
      `A unmount delta=${countersAfterDelete.A.unmount - countersBeforeDelete.A.unmount}`);
    await page.click('[data-group-action="readd-a"]');
    await page.waitForFunction(() => {
      const s = window.__groupDemo.snapshot();
      return s.mountedKey === 'A' && s.styleHeight === 'auto';
    }, {timeout: 8000});
    await sleep(200);
    const instReadd = await page.evaluate(() => document.querySelector('.GroupDemo:not(.GroupDemo--two-layer) [data-group-panel="A"]').getAttribute('data-instance-id'));
    const countersAfterReadd = await page.evaluate(() => window.__groupDemo.counters());
    check('re-added same key is a new instance id', instReadd !== instAReorderAfter, `${instAReorderAfter} -> ${instReadd}`);
    check('re-added A increments mount count', countersAfterReadd.A.mount - countersAfterDelete.A.mount === 1,
      `A mount delta=${countersAfterReadd.A.mount - countersAfterDelete.A.mount}`);

    // --- Check 6: two-layer concurrent switch -----------------------------
    await page.evaluate(() => window.scrollTo(0, document.body.scrollHeight));
    await sleep(200);
    const twoBefore = await page.evaluate(() => window.__groupTwoLayer.snapshot());
    check('two-layer demo initial O1/O1-X mounted', twoBefore.outerKey === 'O1' && twoBefore.counters['O1-X'].mount === 1, JSON.stringify(twoBefore.counters));

    // Click outer O2 and inner O1 switch back-to-back (overlapping handoffs).
    await page.click('[data-two-layer-outer-switch="O2"]');
    await page.click('[data-inner-switch="O1"]');

    let outerMidObserved = false;
    const twoStart = Date.now();
    while (Date.now() - twoStart < 2000) {
      const mid = await page.evaluate(() => {
        const outer = document.querySelector('.GroupDemo--two-layer .GroupDemo--collapse');
        const o2 = document.querySelector('[data-two-layer-outer="O2"]');
        return {h: outer ? outer.clientHeight : 0, o2: Boolean(o2)};
      });
      if (mid.h > 40 && mid.h < 500 && !mid.o2) {
        outerMidObserved = true;
        break;
      }
      await sleep(25);
    }
    check('two-layer: outer O1 mid-close observed with O2 absent', outerMidObserved);

    await page.waitForFunction(() => {
      const s = window.__groupTwoLayer.snapshot();
      return s.outerKey === 'O2' && s.counters.O2.mount === 1 && s.counters['O2-X'].mount === 1;
    }, {timeout: 10000});
    await sleep(400);
    const twoAfter = await page.evaluate(() => window.__groupTwoLayer.snapshot());
    check('two-layer: O1 unmounted and O2 + its inner X mounted',
      twoAfter.counters.O1.unmount === 1 && twoAfter.counters.O2.mount === 1 && twoAfter.counters['O2-X'].mount === 1,
      JSON.stringify(twoAfter.counters));
    check('two-layer: inner O1 X->Y handoff ran inside O1', twoAfter.counters['O1-Y'].mount >= 1 && twoAfter.counters['O1-X'].unmount >= 1,
      `O1-X u=${twoAfter.counters['O1-X'].unmount}, O1-Y m=${twoAfter.counters['O1-Y'].mount}`);

    await page.screenshot({path: path.join(EVIDENCE_DIR, 'group-demo-final.png'), fullPage: true});

    check('no uncaught page errors', pageErrors.length === 0, pageErrors.slice(0, 3).join(' | '));
  } catch (err) {
    check('browser check executed without harness error', false, err && err.stack ? err.stack : String(err));
  } finally {
    const failed = results.filter(r => !r.ok);
    const reportPath = path.join(EVIDENCE_DIR, 'browser-check-report.txt');
    fs.writeFileSync(reportPath, report.join('\n') + `\n\n${results.length - failed.length}/${results.length} checks passed\n`);
    console.log(`\n${results.length - failed.length}/${results.length} browser checks passed`);
    console.log(`Evidence: ${EVIDENCE_DIR}`);
    await browser.close();
    process.exit(failed.length === 0 ? 0 : 1);
  }
}

main().catch(err => {
  console.error(err);
  process.exit(1);
});
