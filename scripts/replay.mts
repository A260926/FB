// Replays synthetic GraphQL incremental-delivery (multipart/mixed) responses
// through both entry points, once as a single chunk and once re-chunked,
// and times a large @stream payload arriving in small network chunks.
//
//   node --no-warnings scripts/replay.mts [rounds]

import { meros as merosNode } from '../src/node.ts';
import { meros as merosBrowser } from '../src/browser.ts';

const rounds = Number(process.argv[2] || 200);

function rng(seed: number) {
	let s = seed >>> 0 || 1;
	return () => {
		s ^= s << 13; s >>>= 0;
		s ^= s >>> 17;
		s ^= s << 5; s >>>= 0;
		return s / 4294967296;
	};
}

function response(r: () => number, boundary: string) {
	const n = 2 + Math.floor(r() * 5);
	let out = '';
	for (let i = 0; i < n; i++) {
		const payload =
			i === 0
				? { data: { user: { id: 'u1', name: 'Zoë' } }, hasNext: true }
				: {
						incremental: [{ items: [{ id: i, title: 'x'.repeat(Math.floor(r() * 60)) }], path: ['user', 'feed', i] }],
						hasNext: i < n - 1,
				  };
		out += `\r\n--${boundary}\r\ncontent-type: application/json; charset=utf-8\r\n\r\n${JSON.stringify(payload)}`;
	}
	return Buffer.from(out + `\r\n--${boundary}--\r\n`);
}

function cutsFor(r: () => number, len: number, max: number) {
	const cuts: number[] = [];
	for (let p = 0; ; ) {
		p += 1 + Math.floor(r() * max);
		if (p >= len) return cuts;
		cuts.push(p);
	}
}

function slices(buf: Buffer, cuts: number[]) {
	const out: Buffer[] = [];
	let p = 0;
	for (const c of cuts) out.push(buf.subarray(p, (p = c)));
	out.push(buf.subarray(p));
	return out;
}

const ctype = (b: string) => `multipart/mixed; boundary="${b}"; deferSpec=20220824`;

async function viaNode(parts: Buffer[], boundary: string) {
	const res: any = {
		headers: { 'content-type': ctype(boundary) },
		async *[Symbol.asyncIterator]() {
			for (const p of parts) yield p;
		},
	};
	const out: string[] = [];
	for await (const p of (await merosNode(res)) as any)
		out.push(p.json ? JSON.stringify(p.body) : `raw(${String(p.body).length}B)`);
	return out;
}

async function viaBrowser(parts: Buffer[], boundary: string) {
	let i = 0;
	const body = new ReadableStream<Uint8Array>({
		pull(c) {
			i < parts.length ? c.enqueue(new Uint8Array(parts[i++])) : c.close();
		},
	});
	const res = new Response(body, { headers: { 'content-type': ctype(boundary) } });
	const out: string[] = [];
	for await (const p of (await merosBrowser(res)) as any)
		out.push(p.json ? JSON.stringify(p.body) : `raw(${String(p.body).length}B)`);
	return out;
}

for (const [name, run] of [['node', viaNode], ['browser', viaBrowser]] as const) {
	let bad = 0;
	let first = '';
	for (let seed = 1; seed <= rounds; seed++) {
		const r = rng(seed);
		const boundary = seed % 2 ? '-' : 'graphql';
		const buf = response(r, boundary);
		const whole = await run([buf], boundary);
		const split = await run(slices(buf, cutsFor(r, buf.length, 256)), boundary);
		if (JSON.stringify(whole) !== JSON.stringify(split)) {
			bad++;
			first ||= `seed ${seed}: ${whole.length} parts whole, ${split.length} parts re-chunked [${split.filter((s) => s.startsWith('raw')).join(', ')}]`;
		}
	}
	console.log(`${name}: ${rounds - bad}/${rounds} re-chunked replays identical to single-chunk parse${first ? `; first difference ${first}` : ''}`);
}

// One @stream payload of a few MB delivered in 2 KiB network chunks.
const items = Array.from({ length: 30000 }, (_, i) => ({ id: i, name: `item-${i}`, tags: ['a', 'b'] }));
const big = Buffer.from(
	`\r\n---\r\ncontent-type: application/json; charset=utf-8\r\n\r\n` +
		JSON.stringify({ data: { list: [] }, hasNext: true }) +
		`\r\n---\r\ncontent-type: application/json; charset=utf-8\r\n\r\n` +
		JSON.stringify({ incremental: [{ items, path: ['list', 0] }], hasNext: false }) +
		`\r\n-----\r\n`,
);
const net = slices(big, Array.from({ length: Math.floor(big.length / 2048) }, (_, i) => (i + 1) * 2048));
for (const [name, run] of [['node', viaNode], ['browser', viaBrowser]] as const) {
	const t = performance.now();
	await run(net, '-');
	const ms = performance.now() - t;
	console.log(`${name}: ${(big.length / 1048576).toFixed(2)} MiB in ${net.length} chunks -> ${ms.toFixed(0)} ms (${(big.length / 1048576 / (ms / 1000)).toFixed(1)} MiB/s)`);
}
