import { makePushPullAsyncIterableIterator } from '@n1ru4l/push-pull-async-iterable-iterator';

import { suite } from 'uvu';
import * as assert from 'uvu/assert';
import {
	makePart,
	preamble,
	tail,
	wrap,
	type Meros,
	type Responder,
} from '../mocks';

export default (meros: Meros, responder: Responder) => {
	const Streaming = suite('streaming');

	// Deterministic PRNG so random re-chunkings are reproducible.
	function rng(seed: number) {
		let s = seed >>> 0 || 1;
		return () => {
			s ^= s << 13;
			s >>>= 0;
			s ^= s >>> 17;
			s ^= s << 5;
			s >>>= 0;
			return s / 4294967296;
		};
	}

	// Every way a proxy could re-deliver the same bytes.
	function splittings(raw: Buffer, seed: number): Buffer[][] {
		const out: Buffer[][] = [[raw]];

		// Every single cut point, including cuts through a delimiter line.
		for (let c = 1; c < raw.length; c++) {
			out.push([raw.subarray(0, c), raw.subarray(c)]);
		}

		// One byte at a time.
		out.push(
			Array.from({ length: raw.length }, (_, i) =>
				raw.subarray(i, i + 1),
			),
		);

		// Random small chunks.
		for (let variant = 0; variant < 4; variant++) {
			const r = rng(seed + variant * 977);
			const chunks: Buffer[] = [];
			for (let p = 0; p < raw.length; ) {
				const size = 1 + Math.floor(r() * 32);
				chunks.push(raw.subarray(p, Math.min(p + size, raw.length)));
				p += size;
			}
			out.push(chunks);
		}

		return out;
	}

	const serialize = (parts: any[]) =>
		parts.map(({ json, headers, body }) => ({
			json,
			headers,
			body: json ? body : String(body),
		}));

	async function collect(
		chunks: Buffer[],
		boundary: string,
		multiple: boolean,
	) {
		const { asyncIterableIterator, pushValue } =
			makePushPullAsyncIterableIterator();
		const response = await responder(asyncIterableIterator, boundary);
		const parts = await meros(
			response,
			multiple ? { multiple: true } : undefined,
		);

		for (const chunk of chunks) pushValue([chunk]);

		const collection: any[] = [];
		for await (let item of parts) {
			for (let part of Array.isArray(item) ? item : [item])
				collection.push(part);
		}
		return serialize(collection);
	}

	for (let boundary of ['-', '---', 'graphql', 'x'.repeat(40)]) {
		Streaming(
			`any re-chunking matches a whole-buffer parse :: ${boundary}`,
			async () => {
				const raw = Buffer.from(
					[
						preamble,
						wrap,
						makePart({ initial: true, hasNext: true }),
						wrap,
						// A boundary-like sequence must stay part of the body.
						makePart({
							note: `--${boundary}`,
							deep: { value: '---' },
						}),
						wrap,
						makePart('plain text\r\nwith newlines'),
						wrap,
						makePart({ final: true, hasNext: false }),
						tail,
					]
						.map((piece) =>
							typeof piece === 'function'
								? piece(boundary)
								: piece,
						)
						.join(''),
				);

				const reference = await collect([raw], boundary, false);

				for (let chunks of splittings(raw, boundary.length + 11)) {
					assert.equal(
						await collect(chunks, boundary, false),
						reference,
					);
					// multiple:true must flatten into the exact same sequence.
					assert.equal(
						await collect(chunks, boundary, true),
						reference,
					);
				}
			},
		);
	}

	Streaming(
		'a delimiter split across chunks still yields every part',
		async () => {
			const boundary = 'graphql';
			const raw = Buffer.from(
				[
					preamble,
					wrap,
					makePart({ one: 1 }),
					wrap,
					makePart({ two: 2 }),
					tail,
				]
					.map((piece) =>
						typeof piece === 'function' ? piece(boundary) : piece,
					)
					.join(''),
			);

			// Cut specifically at every offset of the first boundary occurrence.
			const marker = Buffer.from(`--${boundary}`);
			const at = raw.indexOf(marker);
			for (let cut = at - 2; cut <= at + marker.length + 2; cut++) {
				if (cut <= 0 || cut >= raw.length) continue;
				const parts = await collect(
					[raw.subarray(0, cut), raw.subarray(cut)],
					boundary,
					false,
				);
				assert.is(parts.length, 2);
			}
		},
	);

	Streaming.run();
};
