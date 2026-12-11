import type { IncomingMessage } from 'node:http';
import type { Readable } from 'node:stream';

import type { Options, Part } from 'meros';
import type { Arrayable } from './shared';
import { ByteQueue, buildPart, createParser } from './core.ts';

async function* generate<T>(
	stream: Readable,
	boundary: string,
	options?: Options,
): AsyncGenerator<Arrayable<Part<T, Buffer>>> {
	let is_eager = !options || !options.multiple;

	let queue = new ByteQueue();
	let parser = createParser(Array.from(Buffer.from(boundary, 'utf8')));
	let decoder = new TextDecoder('utf8');
	let build = (section_end: number) =>
		buildPart<T, Buffer>(queue, section_end, decoder, (pieces) =>
			Buffer.concat(pieces),
		) as Part<T, Buffer>;

	let batch: Part<T, Buffer>[] = [];
	let on_part = (section_end: number) => batch.push(build(section_end));

	for await (let chunk of stream) {
		queue.push(chunk as Buffer);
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
}

export async function meros<T = object>(
	response: IncomingMessage,
	options?: Options,
) {
	let ctype = response.headers['content-type'];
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

	return generate<T>(response, boundary, options);
}
