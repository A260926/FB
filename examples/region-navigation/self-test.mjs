// Starts the database-free region-navigation Go example and drives a real
// browser round trip: filter clicks, back/forward, a failed navigation that
// keeps the old content, and the region-external favorite/input controls.
import {spawn} from 'node:child_process';
import {mkdtemp, rm} from 'node:fs/promises';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import assert from 'node:assert/strict';

const chrome =
    process.env.CHROME_BIN ||
    '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
const repoRoot = join(new URL('../../', import.meta.url).pathname);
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
let profile;
const pending = new Map();
let seq = 0;

async function main() {
    profile = await mkdtemp(join(tmpdir(), 'fir-region-example-'));
    server = spawn('go', ['run', '-mod=vendor', './examples/region-navigation'], {
        cwd: repoRoot,
        detached: true,
        env: process.env,
        stdio: ['ignore', 'pipe', 'pipe'],
    });
    let serverLog = '';
    server.stderr.on('data', (x) => (serverLog += x));
    const baseURL = await bounded(
        new Promise((resolve, reject) => {
            let buf = '';
            server.stdout.on('data', (x) => {
                buf += x;
                const m = buf.match(/REGION_NAV_SERVER (http:\/\/[^\s]+)/);
                if (m) resolve(m[1]);
            });
            server.on('error', reject);
            server.on('exit', (code) =>
                reject(new Error('server exited ' + code + ' ' + serverLog))
            );
        }),
        'example server'
    );

    try {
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

        await cdp('Page.navigate', {url: baseURL + '/'});
        await wait(
            `document.readyState==='complete' && window.Alpine && ` +
                `document.querySelector('[data-fir-navigation="themes"]')`
        );

        // region-external input keeps its node and value.
        await evaluate(
            `document.querySelector('#outside-input').value='typed in example'`
        );
        const outsideNode = await evaluate(
            `document.querySelector('#outside-input')`
        );
        assert.ok(outsideNode, 'outside input exists');

        // click through the fixed palettes using real links.
        for (const theme of ['ocean', 'forest', 'sunset']) {
            await evaluate(
                `document.querySelector('#filter-${theme}').click()`
            );
            await wait(
                `document.querySelector('#theme-label').textContent` +
                    `.toLowerCase().includes('${theme}')`
            );
            assert.match(
                await evaluate('window.location.search'),
                new RegExp(`theme=${theme}`)
            );
        }

        // back and forward re-render through OnLoad from the query string.
        await evaluate('window.history.go(-1)');
        await wait(
            `document.querySelector('#theme-label').textContent` +
                `.toLowerCase().includes('forest')`
        );
        await evaluate('window.history.go(1)');
        await wait(
            `document.querySelector('#theme-label').textContent` +
                `.toLowerCase().includes('sunset')`
        );

        // the region-external node and its value survived untouched.
        assert.equal(
            await evaluate(
                `document.querySelector('#outside-input').value`
            ),
            'typed in example'
        );

        // a failed navigation keeps the previous content and address.
        const addressBefore = await evaluate('window.location.href');
        const labelBefore = await evaluate(
            `document.querySelector('#theme-label').textContent`
        );
        let errors = 0;
        await evaluate(
            `window.addEventListener('fir:navigation:error',()=>{});` +
                `window.__errs=0;` +
                `addEventListener('fir:navigation:error',()=>__errs++)`
        );
        await evaluate(`document.querySelector('#filter-broken').click()`);
        await wait('window.__errs>=1');
        assert.equal(await evaluate('window.location.href'), addressBefore);
        assert.equal(
            await evaluate(`document.querySelector('#theme-label').textContent`),
            labelBefore
        );
        errors = await evaluate('window.__errs');
        assert.ok(errors >= 1, 'a navigation error event was dispatched');

        // the favorite nohtml event still works outside the region flow.
        await evaluate(`document.querySelector('#favorite').click()`);
        await wait(
            `document.querySelector('#favorite span').textContent` +
                `.includes('Favorited')`
        );

        console.log(
            'REGION_NAVIGATION_SELF_TEST_OK clicks back/forward failure favorite outside-controls'
        );
    } finally {
        if (ws) ws.close();
        if (browser) browser.kill('SIGTERM');
        if (server) {
            try {
                process.kill(-server.pid, 'SIGTERM');
            } catch {}
        }
        await new Promise((r) => setTimeout(r, 300));
        await rm(profile, {recursive: true, force: true});
    }
}

main().catch((err) => {
    console.error(err);
    process.exit(1);
});
