import {spawn} from 'node:child_process';
import {mkdtemp, rm} from 'node:fs/promises';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import test from 'node:test';
import assert from 'node:assert/strict';

const chrome =
    process.env.CHROME_BIN ||
    '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
const repoRoot = join(new URL('../..', import.meta.url).pathname);

const bounded = (promise, label) =>
    Promise.race([
        promise,
        new Promise((_, reject) => {
            const timer = setTimeout(
                () => reject(new Error('timeout: ' + label)),
                30000
            );
            timer.unref();
        }),
    ]);

let server;
let browser;
let ws;
let baseURL;
const pending = new Map();
let seq = 0;
let profile;

async function startHarness() {
    profile = await mkdtemp(join(tmpdir(), 'fir-region-nav-'));
    server = spawn(
        'go',
        ['run', '-mod=vendor', './alpinejs-plugin/test/regionnavserver'],
        {
            cwd: repoRoot,
            detached: true,
            env: process.env,
            stdio: ['ignore', 'pipe', 'pipe'],
        }
    );
    let serverLog = '';
    server.stderr.on('data', (x) => (serverLog += x));
    baseURL = await bounded(
        new Promise((resolve, reject) => {
            let buf = '';
            server.stdout.on('data', (x) => {
                buf += x;
                const m = buf.match(/REGION_NAV_TEST_SERVER (http:\/\/[^\s]+)/);
                if (m) resolve(m[1]);
            });
            server.on('error', reject);
            server.on('exit', (code) =>
                reject(new Error('server exited ' + code + ' ' + serverLog))
            );
        }),
        'server'
    );

    browser = spawn(
        chrome,
        [
            '--headless=new',
            '--no-sandbox',
            '--disable-dev-shm-usage',
            '--disable-background-networking',
            '--remote-debugging-port=0',
            '--user-data-dir=' + profile,
            '--no-first-run',
            '--no-default-browser-check',
            '--disable-gpu',
            'about:blank',
        ],
        {stdio: ['ignore', 'ignore', 'pipe']}
    );
    const browserURL = await bounded(
        new Promise((resolve, reject) => {
            let buf = '';
            browser.stderr.on('data', (x) => {
                buf += x;
                const m = buf.match(/DevTools listening on (ws:\/\/[^\s]+)/);
                if (m) resolve(m[1]);
            });
            browser.on('error', reject);
            browser.on('exit', (code) =>
                reject(new Error('Chrome exited ' + code + ' ' + buf))
            );
        }),
        'chrome'
    );
    const origin = 'http://' + new URL(browserURL).host;
    const tab = await (
        await fetch(origin + '/json/new?about:blank', {method: 'PUT'})
    ).json();
    ws = new WebSocket(tab.webSocketDebuggerUrl);
    await bounded(
        new Promise((resolve, reject) => {
            ws.addEventListener('open', resolve, {once: true});
            ws.addEventListener('error', reject, {once: true});
        }),
        'cdp'
    );
    ws.addEventListener('message', (event) => {
        const msg = JSON.parse(event.data);
        if (msg.id && pending.has(msg.id)) {
            const item = pending.get(msg.id);
            pending.delete(msg.id);
            msg.error
                ? item.reject(new Error(JSON.stringify(msg.error)))
                : item.resolve(msg.result);
        }
    });
    const cdp = (method, params = {}) =>
        bounded(
            new Promise((resolve, reject) => {
                const id = ++seq;
                pending.set(id, {resolve, reject});
                ws.send(JSON.stringify({id, method, params}));
            }),
            method
        );
    await cdp('Page.enable');
    await cdp('Runtime.enable');
    return cdp;
}

async function stopHarness() {
    if (ws) ws.close();
    if (browser) browser.kill('SIGTERM');
    if (server) {
        try {
            process.kill(-server.pid, 'SIGTERM');
        } catch {}
    }
    await new Promise((r) => setTimeout(r, 300));
    if (profile) await rm(profile, {recursive: true, force: true});
}

let cdp;
const evaluate = async (expression) => {
    const result = await cdp('Runtime.evaluate', {
        expression,
        returnByValue: true,
        awaitPromise: true,
    });
    if (result.exceptionDetails) {
        throw new Error(JSON.stringify(result.exceptionDetails));
    }
    return result.result.value;
};
const wait = async (expression) => {
    const end = Date.now() + 20000;
    while (Date.now() < end) {
        if (await evaluate(expression)) return;
        await new Promise((r) => setTimeout(r, 50));
    }
    throw new Error('condition timeout: ' + expression);
};
const region = () =>
    `document.querySelector('[data-fir-navigation="themes"]')`;

async function freshPage(path = '/?theme=a') {
    await fetch(baseURL + '/__reset');
    await cdp('Page.navigate', {url: baseURL + path});
    await wait(
        `document.readyState==='complete' && window.Alpine && ${region()} && document.querySelector('#theme-name')`
    );
    await wait(`window.history.state && window.history.state.fir`);
    await evaluate(
        `window.__done=0;window.__errors=[];` +
            `addEventListener('fir:navigation:done',e=>__done++);` +
            `addEventListener('fir:navigation:error',e=>__errors.push(e.detail))`
    );
}

test.before(async () => {
    cdp = await startHarness();
});
test.after(async () => {
    await stopHarness();
});

test('A to B to C through real link clicks updates region, title, address and fires done', async () => {
    await freshPage();
    assert.equal(await evaluate(`document.title`), 'a region nav test');
    assert.equal(
        await evaluate(`document.querySelector('#theme-name').textContent`),
        'a'
    );

    // a genuine input-event click, not just element.click()
    const box = await evaluate(
        `(()=>{const r=document.querySelector('#go-b').getBoundingClientRect();` +
            `return {x:r.x+r.width/2,y:r.y+r.height/2}})()`
    );
    await cdp('Input.dispatchMouseEvent', {
        type: 'mousePressed',
        x: box.x,
        y: box.y,
        button: 'left',
        clickCount: 1,
    });
    await cdp('Input.dispatchMouseEvent', {
        type: 'mouseReleased',
        x: box.x,
        y: box.y,
        button: 'left',
        clickCount: 1,
    });
    await wait(`window.__done>=1 && document.querySelector('#theme-name').textContent==='b'`);
    assert.match(await evaluate(`window.location.search`), /theme=b/);
    assert.equal(await evaluate(`document.title`), 'b region nav test');

    await evaluate(`document.querySelector('#go-c').click()`);
    await wait(`window.__done>=2 && document.querySelector('#theme-name').textContent==='c'`);
    assert.match(await evaluate(`window.location.search`), /theme=c/);
    assert.equal(await evaluate('window.__errors.length'), 0);
    // two pushes created two new history entries on top of the initial one
    assert.ok(await evaluate('window.history.length >= 3'));
});

test('back and forward re-GET every entry, restore scroll and never reuse HTML', async () => {
    await freshPage();
    const nonceA = await evaluate(
        `document.querySelector('#render-nonce').textContent`
    );
    await evaluate(`document.querySelector('#go-b').click()`);
    await wait(`document.querySelector('#theme-name').textContent==='b'`);
    await evaluate(`${region()}.scrollTop=33`);
    await wait(`${region()}.scrollTop===33`);
    await evaluate(`document.querySelector('#go-c').click()`);
    await wait(`document.querySelector('#theme-name').textContent==='c'`);

    await evaluate('window.history.go(-2)');
    await wait(`document.querySelector('#theme-name').textContent==='a'`);
    // a fresh render means the pop really issued a new GET
    const nonceAPop = await evaluate(
        `document.querySelector('#render-nonce').textContent`
    );
    assert.notEqual(nonceAPop, nonceA);
    assert.match(await evaluate('window.location.search'), /theme=a/);
    assert.equal(await evaluate(`${region()}.scrollTop`), 0);

    await evaluate('window.history.go(1)');
    await wait(`document.querySelector('#theme-name').textContent==='b'`);
    assert.equal(await evaluate(`${region()}.scrollTop`), 33);
});

test('a failed pop keeps the displayed body and walks the address back without a new entry', async () => {
    await freshPage();
    const lengthBefore = await evaluate('window.history.length');
    await evaluate(`document.querySelector('#go-failonce').click()`);
    await wait(`document.querySelector('#theme-name').textContent==='failonce'`);
    await evaluate(`document.querySelector('#go-b').click()`);
    await wait(`document.querySelector('#theme-name').textContent==='b'`);

    await evaluate('window.history.go(-1)');
    await wait('window.__errors.length>=1');
    // compensation returns the address to the entry still on screen
    await wait(`new URL(window.location).searchParams.get('theme')==='b'`);
    assert.equal(
        await evaluate(`document.querySelector('#theme-name').textContent`),
        'b'
    );
    assert.equal(
        await evaluate('window.history.length'),
        lengthBefore + 2,
        'compensation must not push a look-alike entry'
    );
    assert.equal(
        await evaluate(`window.__errors[0].reason ? 1 : 0`),
        1,
        'error event carries a reason'
    );
    assert.match(await evaluate('window.__errors[0].url'), /theme=failonce/);

    // the compensation popstate must not wedge later navigation
    await evaluate(`document.querySelector('#go-c').click()`);
    await wait(`document.querySelector('#theme-name').textContent==='c'`);
});

test('a click during a failing pop lets only the newest action commit', async () => {
    await freshPage();
    await evaluate(`document.querySelector('#go-failonce').click()`);
    await wait(`document.querySelector('#theme-name').textContent==='failonce'`);
    await evaluate(`document.querySelector('#go-b').click()`);
    await wait(`document.querySelector('#theme-name').textContent==='b'`);

    evaluate('window.history.go(-1)'); // starts a failing, delayed pop
    await new Promise((r) => setTimeout(r, 100));
    await evaluate(`document.querySelector('#go-c').click()`);
    await wait(`document.querySelector('#theme-name').textContent==='c'`);
    assert.match(await evaluate('window.location.search'), /theme=c/);
    // the failed pop must never have replaced the body
    assert.equal(
        await evaluate(`document.body.textContent.includes('unavailable on revisit')`),
        false
    );
});

test('out-of-order responses: a fast later click wins over a slow earlier one', async () => {
    await freshPage();
    evaluate(`document.querySelector('#go-slow-c').click()`); // 800ms
    await new Promise((r) => setTimeout(r, 80));
    await evaluate(`document.querySelector('#go-b').click()`); // fast, newer
    await wait(`document.querySelector('#theme-name').textContent==='b'`);
    // once the slow response finally lands it must still not win
    await new Promise((r) => setTimeout(r, 1200));
    assert.equal(
        await evaluate(`document.querySelector('#theme-name').textContent`),
        'b'
    );
    assert.match(await evaluate('window.location.search'), /theme=b/);
    assert.equal(await evaluate('window.__errors.length'), 0);
});

test('same-URL navigations stay separate entries and replace swaps the current one', async () => {
    await freshPage();
    const lengthStart = await evaluate('window.history.length');
    await evaluate(`document.querySelector('#go-b').click()`);
    await wait(`document.querySelector('#theme-name').textContent==='b'`);
    const firstKey = await evaluate('window.history.state.fir.key');
    await evaluate(`document.querySelector('#prog-push').click()`);
    await wait(`document.querySelector('#theme-name').textContent==='c'`);
    // a second, identical-URL push must not be merged with the first
    await evaluate(`document.querySelector('#go-b').click()`);
    await wait(`document.querySelector('#theme-name').textContent==='b'`);
    const secondKey = await evaluate('window.history.state.fir.key');
    assert.notEqual(firstKey, secondKey);
    assert.equal(
        await evaluate('window.history.length'),
        lengthStart + 3
    );

    // pop back to the first b entry: it re-GETs and gets a fresh nonce
    const nonce = await evaluate(
        `document.querySelector('#render-nonce').textContent`
    );
    await evaluate('window.history.go(-1)');
    await wait(
        `document.querySelector('#render-nonce').textContent !== '${nonce}'`
    );
    assert.equal(
        await evaluate(`document.querySelector('#theme-name').textContent`),
        'c'
    );

    // replace changes the address without growing history
    const lengthNow = await evaluate('window.history.length');
    await evaluate(`document.querySelector('#prog-replace').click()`);
    await wait(`new URL(window.location).searchParams.get('theme')==='a'`);
    assert.equal(await evaluate('window.history.length'), lengthNow);
});

test('region-external nodes keep identity and input values across navigation', async () => {
    await freshPage();
    await evaluate(
        `window.__outside=document.querySelector('#outside');` +
            `window.__outside.value='typed-before-nav';` +
            `window.__widget=document.querySelector('#outside-widget')`
    );
    await evaluate(`document.querySelector('#go-c').click()`);
    await wait(`document.querySelector('#theme-name').textContent==='c'`);
    assert.equal(
        await evaluate('document.querySelector("#outside")===window.__outside'),
        true
    );
    assert.equal(
        await evaluate(
            'document.querySelector("#outside-widget")===window.__widget'
        ),
        true
    );
    assert.equal(
        await evaluate('document.querySelector("#outside").value'),
        'typed-before-nav'
    );
});

test('a late event stamped with the previous page id cannot touch the new region', async () => {
    await freshPage();
    assert.equal(
        await evaluate(`document.querySelector('#event-out').textContent`),
        'event-a'
    );
    // slow HTTP event (1.2s) followed immediately by a fast navigation
    evaluate(`document.querySelector('#ping-slow').click()`);
    await new Promise((r) => setTimeout(r, 100));
    await evaluate(`document.querySelector('#go-b').click()`);
    await wait(`document.querySelector('#theme-name').textContent==='b'`);
    await new Promise((r) => setTimeout(r, 1500));
    // the stale pong (stamped with the previous page id) must not have
    // replaced the new region's event node
    assert.equal(
        await evaluate(`document.querySelector('#event-out').textContent`),
        'event-b'
    );
});

test('same-path redirects use the final URL; hash and download links stay native', async () => {
    await freshPage();
    await evaluate(`document.querySelector('#go-redir').click()`);
    await wait(`new URL(window.location).searchParams.get('theme')==='b'`);
    assert.equal(
        await evaluate(`document.querySelector('#theme-name').textContent`),
        'b'
    );

    const doneBefore = await evaluate('window.__done');
    // pure hash difference: native anchor behaviour, no region navigation
    await evaluate(`document.querySelector('#go-hash').click()`);
    await new Promise((r) => setTimeout(r, 200));
    assert.equal(await evaluate('window.location.hash'), '#anchor');
    assert.equal(await evaluate('window.__done'), doneBefore);
    assert.equal(
        await evaluate(`document.querySelector('#theme-name').textContent`),
        'b'
    );

    // download links are left to the browser as well
    await evaluate(`document.querySelector('#go-download').click()`);
    await new Promise((r) => setTimeout(r, 200));
    assert.equal(await evaluate('window.__done'), doneBefore);
});
