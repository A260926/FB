// Incremental multipart parser shared by the node and browser entry points.
//
// The transport may hand us bytes in absolutely any shape — single bytes,
// random sizes, or cuts through the middle of a delimiter line. To stay
// correct the parser never assumes a token fits inside one chunk: every
// delimiter search remembers a high-water mark and, on a miss, keeps an
// overlap of `token.length - 1` bytes under the cursor so a token straddling
// two chunks can still be found once the rest arrives.
//
// To stay fast incoming chunks are kept in a rolling queue — they are never
// concatenated per network chunk (that turned the parse quadratic) and no
// confirmed byte is scanned twice, which keeps the whole parse linear in the
// response size no matter how small the network chunks get. Section bytes are
// retained only until their closing delimiter is confirmed, at which point
// they are drained and the part is emitted.

const CR = 13; // '\r'
const LF = 10; // '\n'
const DASH = 45; // '-'

export const CRLF: number[] = [CR, LF];
export const DOUBLE_DASH: number[] = [DASH, DASH];
export const CRLFCRLF: number[] = [CR, LF, CR, LF];

export interface PartLike<Body, Fallback> {
	json: boolean;
	headers: Record<string, string>;
	body: Body | Fallback;
}

/**
 * Queue of incoming `Uint8Array` chunks with global-offset indexing.
 * Node `Buffer` chunks are `Uint8Array`s, so both entry points share this.
 *
 * Chunks are never copied or moved: each keeps its absolute start offset
 * (monotonic for the lifetime of the response) and draining only advances a
 * head pointer. All public offsets are relative to the live region; absolute
 * coordinates are used internally so searches can binary-search the chunk
 * that backs any offset.
 */
export class ByteQueue {
	private chunks: (Uint8Array | null)[] = [];
	private abs: number[] = [];
	private head = 0; // index of the first still-live chunk
	private consumed = 0; // absolute bytes already drained
	private pushed = 0; // absolute bytes ever appended
	// Per-needle earliest unscanned absolute offset; keyed by array identity.
	private hints = new Map<number[], number>();

	push(chunk: Uint8Array): void {
		if (!chunk.length) return;
		this.abs.push(this.pushed);
		this.chunks.push(chunk);
		this.pushed += chunk.length;
	}

	get length(): number {
		return this.pushed - this.consumed;
	}

	/** Release `remove` leading live bytes; chunk buffers are dropped whole. */
	drain(remove: number): void {
		if (remove <= 0) return;
		this.consumed += Math.min(remove, this.length);

		while (this.head < this.chunks.length) {
			const chunk = this.chunks[this.head]!;
			if (this.abs[this.head] + chunk.length > this.consumed) break;
			this.chunks[this.head] = null;
			this.head++;
		}

		// Amortized compaction: a long-lived stream drains far more chunks
		// than it ever holds live, so periodically drop the dead prefix to
		// keep both backing arrays proportional to the live region only.
		if (this.head >= 256) {
			this.chunks = this.chunks.slice(this.head);
			this.abs = this.abs.slice(this.head);
			this.head = 0;
		}

		for (const [needle, hint] of this.hints) {
			if (hint < this.consumed) this.hints.set(needle, this.consumed);
		}
	}

	/** Index of the chunk backing `absolute` (must be within live bounds). */
	private chunkIndexAt(absolute: number): number {
		// Rightmost chunk whose absolute start is <= `absolute`.
		let lo = this.head;
		let hi = this.chunks.length - 1;
		let ans = this.head;
		while (lo <= hi) {
			const mid = (lo + hi) >> 1;
			if (this.abs[mid] <= absolute) {
				ans = mid;
				lo = mid + 1;
			} else {
				hi = mid - 1;
			}
		}
		return ans;
	}

	private at(absolute: number): number {
		const i = this.chunkIndexAt(absolute);
		return this.chunks[i]![absolute - this.abs[i]];
	}

	private matches(needle: number[], absolute: number): boolean {
		for (let i = 0; i < needle.length; i++) {
			if (this.at(absolute + i) !== needle[i]) return false;
		}
		return true;
	}

	/**
	 * Locate `needle` at or after live offset `from`. A miss remembers the
	 * largest absolute offset a future match could start at
	 * (`pushed - needle.length + 1`), preserving the `needle.length - 1`
	 * overlap needed for tokens split across chunks.
	 */
	indexOf(needle: number[], from = 0): number {
		const n = needle.length;
		let scan = Math.max(
			this.consumed + from,
			this.hints.get(needle) ?? this.consumed,
		);

		if (this.pushed - scan < n) {
			this.hints.set(needle, Math.max(scan, this.pushed - n + 1));
			return -1;
		}

		let i = this.chunkIndexAt(scan);
		for (; i < this.chunks.length; i++) {
			const chunk = this.chunks[i]!;
			const base = this.abs[i];
			let local = Math.max(0, scan - base);

			// Native first-byte scan per chunk (Buffer and TypedArray both
			// support indexOf with a numeric needle); full verification only
			// runs at the rare candidate positions.
			let candidate: number;
			while ((candidate = chunk.indexOf(needle[0], local)) !== -1) {
				const global = base + candidate;
				if (global + n > this.pushed) break;
				if (this.matches(needle, global)) {
					this.hints.set(needle, global);
					return global - this.consumed;
				}
				local = candidate + 1;
			}

			scan = base + chunk.length;
		}

		this.hints.set(needle, this.pushed - n + 1);
		return -1;
	}

	/** Whether `needle` starts at live offset `at`. */
	has(needle: number[], at: number): boolean {
		const absolute = this.consumed + at;
		return (
			absolute + needle.length <= this.pushed &&
			this.matches(needle, absolute)
		);
	}

	/** Last index of `needle` starting before live offset `before`. */
	lastIndexOf(needle: number[], before: number): number {
		if (before < needle.length) return -1;
		const limit = this.consumed + before;

		let i = this.chunkIndexAt(limit - 1);
		for (; i >= this.head; i--) {
			const chunk = this.chunks[i]!;
			const base = this.abs[i];

			// Native reverse first-byte scan, full verification on candidates.
			let candidate: number;
			let local = Math.min(chunk.length, limit - base) - 1;
			while (
				local >= 0 &&
				(candidate = chunk.lastIndexOf(needle[0], local)) !== -1
			) {
				const global = base + candidate;
				if (global < this.consumed) return -1;
				if (this.matches(needle, global)) return global - this.consumed;
				local = candidate - 1;
			}
		}
		return -1;
	}

	/** Chunk views spanning the live range `[start, end)`. */
	pieces(start: number, end: number): Uint8Array[] {
		const out: Uint8Array[] = [];
		const lo_abs = this.consumed + start;
		const hi_abs = this.consumed + end;

		let i = this.chunkIndexAt(lo_abs);
		for (; i < this.chunks.length; i++) {
			const chunk = this.chunks[i]!;
			const base = this.abs[i];
			const chunk_end = base + chunk.length;
			if (base >= hi_abs) break;
			if (chunk_end <= lo_abs) continue;
			out.push(
				chunk.subarray(
					Math.max(0, lo_abs - base),
					Math.min(chunk.length, hi_abs - base),
				),
			);
		}
		return out;
	}
}

/** Flatten chunk views into one contiguous copy. */
export function flatten(pieces: Uint8Array[]): Uint8Array {
	if (pieces.length === 1) return pieces[0];
	const total = pieces.reduce((acc, piece) => acc + piece.length, 0);
	const out = new Uint8Array(total);
	let offset = 0;
	for (const piece of pieces) {
		out.set(piece, offset);
		offset += piece.length;
	}
	return out;
}

export interface MultipartParser {
	/**
	 * Consume everything currently queued, invoking `onPart` once per
	 * completed section. Returns `true` once `--boundary--` is consumed.
	 */
	step(queue: ByteQueue, onPart: (sectionEnd: number) => void): boolean;
	/**
	 * Stream ended with a delimiter seen but no transport-padding bytes.
	 * Flushes the pending section to mirror tolerant whole-buffer parsing.
	 */
	finish(queue: ByteQueue, onPart: (sectionEnd: number) => void): void;
}

/**
 * Parser for one response. The delimiter tokens are created once and kept
 * stable so the queue's per-needle search hints survive across chunks.
 */
export function createParser(boundary: number[]): MultipartParser {
	// The first delimiter line has no required leading CRLF (the response may
	// start straight at `--boundary`); every subsequent one is CRLF prefixed.
	const first_token = [...DOUBLE_DASH, ...boundary];
	const next_token = [...CRLF, ...first_token];

	let token = first_token;
	let first = true;
	// Live offset of a delimiter whose whole token is buffered but whose two
	// padding bytes are still outstanding; -1 when nothing is pending.
	let pending = -1;

	return {
		step(queue, onPart) {
			for (;;) {
				let idx: number;
				if (pending !== -1) {
					// Resume the delimiter parked on the previous chunk; its
					// offset is still valid because nothing was drained.
					idx = pending;
					if (
						idx + token.length + DOUBLE_DASH.length >
						queue.length
					) {
						return false;
					}
					pending = -1;
				} else {
					idx = queue.indexOf(token, 0);
					if (idx === -1) return false;

					if (
						idx + token.length + DOUBLE_DASH.length >
						queue.length
					) {
						// Park the fully seen delimiter rather than letting the
						// search hint skip it once more bytes arrive.
						pending = idx;
						return false;
					}
				}

				const after = idx + token.length;

				if (first) {
					// Everything before the first delimiter is the preamble,
					// which is never emitted. Keeping the padding CRLF makes
					// the next section start exactly where a single-chunk
					// parse would start.
					first = false;
					token = next_token;
					queue.drain(after);
					continue;
				}

				// The two transport-padding bytes distinguish `--boundary--`
				// (tail) from `--boundary\r\n` (another section follows).
				const is_tail = queue.has(DOUBLE_DASH, after);
				onPart(idx);

				if (is_tail) {
					queue.drain(after + DOUBLE_DASH.length);
					pending = -1;
					return true;
				}

				queue.drain(after);
			}
		},

		finish(queue, onPart) {
			if (pending === -1 || first) return;
			const idx = pending;
			onPart(idx);
			queue.drain(idx + token.length);
			pending = -1;
		},
	};
}

/**
 * Turn a fully buffered section `[0, sectionEnd)` into a part, preserving the
 * entry point's body representation (`Buffer` in node, `string` in browsers).
 */
export function buildPart<Body, Fallback>(
	queue: ByteQueue,
	sectionEnd: number,
	decoder: TextDecoder,
	toRaw: (pieces: Uint8Array[]) => Fallback,
): PartLike<Body, Fallback> {
	// Mirror the historical extraction: blank line location, falling back to
	// offset 3 (indexOf miss + 4) when the section carries no header block.
	const blank = queue.indexOf(CRLFCRLF, 0);
	const header_end = blank !== -1 && blank + 4 <= sectionEnd ? blank + 4 : 3;
	const body_start = Math.min(header_end, sectionEnd);

	// The historical `lastIndexOf('\r\n', header_end) > -1` gate; sections
	// always begin with the delimiter's padding CRLF, so this normally hits.
	const has_leading_crlf =
		queue.lastIndexOf(CRLF, Math.min(header_end, sectionEnd)) > -1;
	const body_end = has_leading_crlf
		? sectionEnd
		: Math.max(body_start, sectionEnd - 1);

	const header_bytes = flatten(
		queue.pieces(0, Math.min(header_end, sectionEnd)),
	);
	const headers: Record<string, string> = {};
	// Preserve the historical parsing: lines are walked in reverse and split
	// on the literal `': '`, so a value containing `': '` keeps its remainder
	// and a line without one yields an empty-string value.
	const header_text = decoder.decode(header_bytes).trim();
	if (header_text) {
		const lines = header_text.split('\r\n');
		for (let i = lines.length - 1; i >= 0; i--) {
			const split = lines[i].split(': ');
			const name = split.shift()!;
			headers[name.toLowerCase()] = split.join(': ');
		}
	}

	const pieces = queue.pieces(body_start, body_end);
	const content_type = headers['content-type'];
	if (content_type && ~content_type.indexOf('application/json')) {
		const bytes = flatten(pieces);
		try {
			return {
				json: true,
				headers,
				body: JSON.parse(decoder.decode(bytes)) as Body,
			};
		} catch (_) {
			// Malformed JSON falls through as a raw body, like before.
		}
	}

	return { json: false, headers, body: toRaw(pieces) };
}
