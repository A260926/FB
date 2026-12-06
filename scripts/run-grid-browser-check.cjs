#!/usr/bin/env node
/**
 * Runs tests/grid-selftest.html in the installed Google Chrome via the
 * Chrome DevTools Protocol (no testcafe/puppeteer dependency).
 *
 * Usage: node scripts/run-grid-browser-check.cjs
 *
 * Exits non-zero if the page reports any failed check or a page error.
 */
'use strict';

const { spawn } = require('child_process');
const fs = require('fs');
const os = require('os');
const path = require('path');
const http = require('http');

const repoRoot = path.resolve(__dirname, '..');
const pageUrl = 'file://' + path.join(repoRoot, 'tests', 'grid-selftest.html');
const chromeCandidates = [
	'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome',
	'/usr/bin/google-chrome',
	'google-chrome',
	'chromium',
	'chromium-browser'
];
const chromePath = chromeCandidates.find(p => {
	try { return fs.existsSync(p); } catch (e) { return false; }
}) || 'google-chrome';

const userDataDir = fs.mkdtempSync(path.join(os.tmpdir(), 'sortable-grid-chrome-'));
const portFile = path.join(userDataDir, 'DevToolsActivePort');

const chromeArgs = [
	'--headless=new',
	'--no-sandbox',
	'--disable-gpu',
	'--no-first-run',
	'--no-default-browser-check',
	'--disable-extensions',
	'--remote-debugging-port=0',
	'--remote-allow-origins=*',
	'--window-size=1360,1100',
	'--user-data-dir=' + userDataDir,
	'about:blank'
];

function sleep(ms) { return new Promise(r => setTimeout(r, ms)); }

function httpJson(url, method) {
	return new Promise((resolve, reject) => {
		const req = http.request(url, { method: method || 'GET' }, res => {
			let data = '';
			res.on('data', c => { data += c; });
			res.on('end', () => {
				try { resolve(JSON.parse(data)); } catch (e) { reject(new Error('bad JSON from ' + url + ': ' + data.slice(0, 200))); }
			});
		});
		req.on('error', reject);
		req.setTimeout(5000, () => req.destroy(new Error('timeout ' + url)));
		req.end();
	});
}

async function waitForDevToolsPort(timeoutMs) {
	const deadline = Date.now() + timeoutMs;
	while (Date.now() < deadline) {
		try {
			const txt = fs.readFileSync(portFile, 'utf8');
			const port = parseInt(txt.split('\n')[0], 10);
			if (port) return port;
		} catch (e) { /* not written yet */ }
		await sleep(150);
	}
	throw new Error('Chrome DevTools port file never appeared');
}

function connectCdp(wsUrl) {
	const ws = new WebSocket(wsUrl);
	let nextId = 1;
	const pending = new Map();
	const eventHandlers = [];

	ws.addEventListener('message', ev => {
		const msg = JSON.parse(ev.data);
		if (msg.id && pending.has(msg.id)) {
			const { resolve, reject } = pending.get(msg.id);
			pending.delete(msg.id);
			if (msg.error) reject(new Error('CDP error: ' + JSON.stringify(msg.error)));
			else resolve(msg.result);
		} else if (msg.method) {
			eventHandlers.forEach(fn => { try { fn(msg); } catch (e) {} });
		}
	});

	return new Promise((resolve, reject) => {
		ws.addEventListener('open', () => {
			resolve({
				send(method, params) {
					const id = nextId++;
					return new Promise((res, rej) => {
						pending.set(id, { resolve: res, reject: rej });
						ws.send(JSON.stringify({ id, method, params: params || {} }));
					});
				},
				onEvent(fn) { eventHandlers.push(fn); },
				close() { try { ws.close(); } catch (e) {} }
			});
		});
		ws.addEventListener('error', reject);
	});
}

(async function main() {
	const consoleMessages = [];
	const pageErrors = [];
	let chrome;

	try {
		chrome = spawn(chromePath, chromeArgs, { stdio: ['ignore', 'pipe', 'pipe'] });
		chrome.stderr.on('data', d => {
			const line = d.toString();
			if (/ERROR|error|Failed|fatal/i.test(line) && !/GPU|gpu|GL |Vulkan|Fontconfig|dbus|sandbox/i.test(line)) {
				consoleMessages.push('[chrome] ' + line.trim().slice(0, 300));
			}
		});
		chrome.on('exit', code => { if (code && code !== 0) consoleMessages.push('[chrome exited ' + code + ']'); });

		const port = await waitForDevToolsPort(20000);
		const version = await httpJson('http://127.0.0.1:' + port + '/json/version');
		const browserWs = version.webSocketDebuggerUrl;

		// Create a blank target and attach to it; Page.navigate below loads
		// the self-test page fresh in the CDP-attached session.
		let target;
		try {
			target = await httpJson('http://127.0.0.1:' + port + '/json/new?about:blank', 'PUT');
		} catch (e) {
			target = await httpJson('http://127.0.0.1:' + port + '/json/new?about:blank', 'GET');
		}

		const cdp = await connectCdp(target.webSocketDebuggerUrl);
		cdp.onEvent(msg => {
			if (msg.method === 'Runtime.consoleAPICalled') {
				const args = (msg.params.args || []).map(a => a.value != null ? a.value : (a.description || a.type)).join(' ');
				consoleMessages.push('[' + msg.params.type + '] ' + args);
			}
			if (msg.method === 'Runtime.exceptionThrown') {
				const ex = msg.params.exceptionDetails;
				pageErrors.push((ex.exception && ex.exception.description) || ex.text || 'page exception');
			}
			if (msg.method === 'Log.entryAdded' && msg.params.entry && msg.params.entry.level === 'error') {
				pageErrors.push(msg.params.entry.text);
			}
		});

		await cdp.send('Runtime.enable');
		await cdp.send('Log.enable');
		await cdp.send('Page.enable');
		await cdp.send('Page.navigate', { url: pageUrl });

		let done = null;
		const deadline = Date.now() + 90000;
		while (Date.now() < deadline) {
			await sleep(700);
			const evalRes = await cdp.send('Runtime.evaluate', {
				expression: 'window.__SELFTEST_DONE ? JSON.stringify(window.__SELFTEST_DONE) : null',
				returnByValue: true
			});
			const val = evalRes.result && evalRes.result.value;
			if (val) { done = JSON.parse(val); break; }
		}

		if (!done) {
			console.error('TIMEOUT: self-test did not finish. Console output:');
			console.error(consoleMessages.slice(-30).join('\n'));
			process.exit(2);
		}

		console.log('\n=== Grid browser self-test (' + done.pass + '/' + done.total + ' passed, ' + done.ms + 'ms) ===');
		done.results.forEach(r => {
			console.log((r.ok ? 'PASS ' : 'FAIL ') + r.name + (r.detail ? '  [' + r.detail + ']' : ''));
		});

		const realPageErrors = pageErrors.filter(e => !/favicon|Failed to load resource/i.test(e));
		if (consoleMessages.length) {
			console.log('\n--- console/chrome messages (' + consoleMessages.length + ') ---');
			console.log(consoleMessages.slice(-25).join('\n'));
		}
		if (realPageErrors.length) {
			console.log('\n--- page errors ---');
			console.log(realPageErrors.join('\n'));
		}

		cdp.close();
		chrome.kill('SIGTERM');

		if (done.fail > 0 || realPageErrors.length > 0) process.exit(1);
		console.log('\nBROWSER CHECK OK');
		process.exit(0);
	} catch (err) {
		console.error('runner failed:', err && err.stack || err);
		try { chrome && chrome.kill('SIGKILL'); } catch (e) {}
		process.exit(2);
	} finally {
		try { fs.rmSync(userDataDir, { recursive: true, force: true }); } catch (e) {}
	}
})();
