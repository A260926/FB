// Compare streamTokenizer() with tokenize() on real stylesheets, and watch memory on a large bundle.
//
//   node scripts/stream-check.mjs                      # differential run over the bundled stylesheets
//   node scripts/stream-check.mjs --max-chunk 16 --seeds 50
//   node --expose-gc scripts/stream-check.mjs --memory --mb 32 [--chunk-size 65536]
//
// Run `npm run build` first.
import fs from 'node:fs';
import path from 'node:path';
import { streamTokenizer, tokenize } from '../dist/index.mjs';

const args = process.argv.slice(2);
function opt(name, fallback) {
	const i = args.indexOf(`--${name}`);
	return i >= 0 ? args[i + 1] : fallback;
}

const root = path.resolve(import.meta.dirname, '..');
const files = args.filter((a, i) => !a.startsWith('--') && !(i > 0 && args[i - 1].startsWith('--') && args[i - 1] !== '--memory'));
const inputs = files.length ? files : ['test/stream/fixtures/components.css', 'test/community/bootstrap.css', 'test/community/open-props.css'];

function rng(seed) {
	let s = seed >>> 0 || 1;
	return () => {
		s ^= s << 13; s >>>= 0;
		s ^= s >>> 17;
		s ^= s << 5; s >>>= 0;
		return s / 4294967296;
	};
}

function streamed(chunks) {
	const tokens = [];
	const errors = [];
	const st = streamTokenizer({}, {
		onToken: (t) => tokens.push(t),
		onParseError: (e) => errors.push([e.message, e.sourceStart, e.sourceEnd]),
	});
	for (const c of chunks) {
		st.write(c);
	}
	st.end();
	return { tokens, errors };
}

function differential() {
	const maxChunk = Number(opt('max-chunk', 64));
	const seeds = Number(opt('seeds', 20));
	let bad = 0;
	let total = 0;
	for (const file of inputs) {
		const css = fs.readFileSync(path.resolve(root, file), 'utf8');
		const errors = [];
		const expected = tokenize({ css }, { onParseError: (e) => errors.push([e.message, e.sourceStart, e.sourceEnd]) }).map((t) => JSON.stringify(t));
		const expectedErrors = JSON.stringify(errors);
		let fileBad = 0;
		let firstDiff = '';
		for (let seed = 1; seed <= seeds; seed++) {
			const r = rng(seed);
			const chunks = [];
			for (let i = 0; i < css.length;) {
				const n = 1 + Math.floor(r() * maxChunk);
				chunks.push(css.slice(i, i + n));
				i += n;
			}
			const got = streamed(chunks);
			const gotTokens = got.tokens.map((t) => JSON.stringify(t));
			total++;
			const at = gotTokens.findIndex((t, i) => t !== expected[i]);
			if (at >= 0 || gotTokens.length !== expected.length || JSON.stringify(got.errors) !== expectedErrors) {
				fileBad++;
				if (!firstDiff) {
					const i = at >= 0 ? at : Math.min(gotTokens.length, expected.length);
					firstDiff = `seed ${seed}, token #${i}\n    stream:   ${String(gotTokens[i]).slice(0, 160)}\n    tokenize: ${String(expected[i]).slice(0, 160)}`;
				}
			}
		}
		bad += fileBad;
		console.log(`${file}: ${css.length} chars, ${expected.length} tokens, ${fileBad}/${seeds} chunkings differ (chunks of 1..${maxChunk})`);
		if (firstDiff) {
			console.log(`  first difference: ${firstDiff}`);
		}
	}
	console.log(`${bad}/${total} streamed runs differ from tokenize()`);
	process.exitCode = bad ? 1 : 0;
}

function memory() {
	if (typeof global.gc !== 'function') {
		console.error('run with node --expose-gc');
		process.exit(2);
	}
	const target = Number(opt('mb', 32)) * 1024 * 1024;
	const chunkSize = Number(opt('chunk-size', 65536));
	// Our production bundle: vendor stylesheets wrapped in a cascade layer.
	const unit = fs.readFileSync(path.resolve(root, 'test/community/bootstrap.css'), 'utf8');
	const head = '@layer vendor{';
	let tokens = 0;
	const st = streamTokenizer({}, { onToken: () => { tokens++; } });
	global.gc();
	const baseline = process.memoryUsage().heapUsed;
	let peak = 0;
	let pending = head;
	let fed = 0;
	let n = 0;
	const t0 = Date.now();
	while (fed < target) {
		while (pending.length < chunkSize) pending += unit + '\n';
		st.write(pending.slice(0, chunkSize));
		pending = pending.slice(chunkSize);
		fed += chunkSize;
		if (++n % 32 === 0) {
			global.gc();
			const used = process.memoryUsage().heapUsed - baseline;
			peak = Math.max(peak, used);
			if (n % 128 === 0) {
				console.log(`  fed ${(fed / 1048576).toFixed(0)} MiB, retained heap +${(used / 1048576).toFixed(1)} MiB`);
			}
		}
	}
	st.write(pending + '}');
	st.end();
	console.log(`fed ${(fed / 1048576).toFixed(1)} MiB in ${chunkSize}-char chunks, ${tokens} tokens, ${Date.now() - t0} ms, peak retained heap +${(peak / 1048576).toFixed(1)} MiB`);
}

if (args.includes('--memory')) {
	memory();
} else {
	differential();
}
