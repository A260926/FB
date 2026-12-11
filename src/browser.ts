import type { Options, Part } from 'meros';

import type { Arrayable } from './shared';
import { ByteQueue, buildPart, createParser, flatten } from './core.ts';

async function* generate<T>(
	stream: ReadableStream<Uint8Array>,
	boundary: string,
	options?: Options,
): AsyncGenerator<Arrayable<Part<T, string>>> {
	let decoder = new TextDecoder('utf8');
	let reader = stream.getReader();
	let is_eager = !options || !options.multiple;

	let queue = new ByteQueue();
	let parser = createParser(Array.from(new TextEncoder().encode(boundary)));
	let build = (section_end: number) =>
		buildPart<T, string>(queue, section_end, decoder, (pieces) =>
			decoder.decode(flatten(pieces)),
		) as Part<T, string>;

	let batch: Part<T, string>[] = [];
	let on_part = (section_end: number) => batch.push(build(section_end));

	try {
		let result: ReadableStreamReadResult<Uint8Array>;
		while (!(result = await reader.read()).done) {
			queue.push(result.value);
			batch = [];

			let done = parser.step(queue, on_part);
			if (is_eager) {
				for (let part of batch) yield part;
			} else if (batch.length) {
				yield batch;
			}

			if (done) break;
		}

		// Tolerate a stream that ends right after a delimiter, before its
		// transport-padding bytes: emit the section a whole-buffer parse would.
		if (queue.length) {
			batch = [];
			parser.finish(queue, on_part);
			if (is_eager) {
				for (let part of batch) yield part;
			} else if (batch.length) {
				yield batch;
			}
		}
	} finally {
		await reader.cancel();
	}
}

export async function meros<T = object>(response: Response, options?: Options) {
	if (!response.ok || !response.body || response.bodyUsed) return response;

	let ctype = response.headers.get('content-type');
	if (!ctype || !~ctype.indexOf('multipart/')) return response;

	let idx_boundary = ctype.indexOf('boundary=');
	let boundary = '-';
	if (!!~idx_boundary) {
		let idx_boundary_len = idx_boundary + 9; // +9 for 'boundary='.length
		let eo_boundary = ctype.indexOf(';', idx_boundary_len); // strip any parameter

		boundary = ctype
			.slice(idx_boundary_len, eo_boundary > -1 ? eo_boundary : undefined)
			.trim()
			.replace(/"/g, '');
	}

	return generate<T>(response.body, boundary, options);
}
