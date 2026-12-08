import type { Options, Part } from 'meros';

import type { Arrayable } from './shared';

async function* generate<T>(
	stream: ReadableStream<Uint8Array>,
	boundary: string,
	options?: Options,
): AsyncGenerator<Arrayable<Part<T, string>>> {
	let decoder = new TextDecoder('utf8');
	let reader = stream.getReader();
	let is_eager = !options || !options.multiple;

	// the first delimiter is found without a leading CRLF,
	// every delimiter after it carries one
	let delim = boundary;
	let delim_main = `\r\n${boundary}`;
	let len_delim = delim.length;

	// text seen but not yet consumed, kept as a list of chunks so
	// that arriving data is never re-copied or re-scanned; `tail`
	// holds the last `len_delim - 1` characters of it — the only
	// place a delimiter could start astride two chunks
	let chunks: string[] = [];
	let len_chunks = 0;
	let tail = '';

	let buffer: string;
	let payloads = [];
	let in_main = false;
	let tmp;

	try {
		let result: ReadableStreamReadResult<Uint8Array>;
		outer: while (!(result = await reader.read()).done) {
			let chunk = decoder.decode(result.value, { stream: true });

			payloads = [];

			// search the new chunk, together with the tail of the
			// text that came before it
			let scan = tail ? tail + chunk : chunk;
			let idx_boundary = scan.indexOf(delim);

			if (!~idx_boundary) {
				chunks.push(chunk);
				len_chunks += chunk.length;
				tail = scan.slice(Math.max(0, scan.length - (len_delim - 1)));
				continue;
			}

			// offset of the delimiter within everything buffered so far
			idx_boundary += len_chunks - tail.length;
			chunks.push(chunk);
			buffer = chunks.join('');
			chunks = [];
			len_chunks = 0;
			tail = '';

			while (~idx_boundary) {
				let current = buffer.slice(0, idx_boundary);
				let next = buffer.slice(idx_boundary + len_delim);

				if (!in_main) {
					delim = delim_main;
					in_main = true;
					len_delim = delim.length;
				} else {
					let idx_headers = current.indexOf('\r\n\r\n') + 4; // 4 -> '\r\n\r\n'.length
					let last_idx = current.lastIndexOf('\r\n', idx_headers);

					let is_json = false;
					let body: T | string = current.slice(
						idx_headers,
						last_idx > -1 ? undefined : last_idx,
					);

					let arr_headers = String(current.slice(0, idx_headers))
						.trim()
						.split('\r\n');

					let headers: Record<string, string> = {};
					let len = arr_headers.length;
					for (
						;
						(tmp = arr_headers[--len]);
						tmp = tmp.split(': '),
							headers[tmp.shift()!.toLowerCase()] = tmp.join(': ')
					);

					tmp = headers['content-type'];
					if (tmp && !!~tmp.indexOf('application/json')) {
						try {
							body = JSON.parse(body) as T;
							is_json = true;
						} catch (_) {}
					}

					tmp = { headers, body, json: is_json } as Part<T, string>;
					is_eager ? yield tmp : payloads.push(tmp);

					// hit a tail boundary, break
					if ('--' === next.slice(0, 2)) break outer;
				}

				buffer = next;
				idx_boundary = buffer.indexOf(delim);
			}

			if (buffer.length) {
				chunks.push(buffer);
				len_chunks = buffer.length;
				tail = buffer.slice(
					Math.max(0, buffer.length - (len_delim - 1)),
				);
			}

			if (payloads.length) yield payloads;
		}
	} finally {
		if (payloads.length) yield payloads;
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

	return generate<T>(response.body, `--${boundary}`, options);
}
