import type { CSSToken } from '../interfaces/token';
import type { ParseError } from '../interfaces/error';
import { TokenType } from '../interfaces/token';
import { tokenizer } from '../tokenizer';
import { createBoundaryScanner } from './scanner';

/**
 * A push-based tokenizer for CSS that arrives in pieces (network responses, file streams, build pipelines).
 */
export interface StreamTokenizer {
	/** Feed the next piece of CSS text. */
	write(chunk: string): void,
	/** Signal the end of the input. Emits the remaining tokens followed by the EOF token. */
	end(): void,
}

/**
 * Create a streaming tokenizer.
 *
 * The tokens (and parse errors) emitted over all `write` calls and the final `end` call
 * are the same as `tokenize({ css: <all chunks joined> })` would produce,
 * with offsets relative to the start of the whole input.
 */
export function streamTokenizer(
	input: {
		unicodeRangesAllowed?: boolean,
	},
	options: {
		onToken: (token: CSSToken) => void,
		onParseError?: (error: ParseError) => void,
	},
): StreamTokenizer {
	const unicodeRangesAllowed = input.unicodeRangesAllowed ?? false;
	const onToken = options.onToken;
	const onParseError = options.onParseError;
	const scanner = createBoundaryScanner();

	/** Text received but not tokenized yet. */
	let buffer = '';
	/** Offset of `buffer[0]` in the whole input. */
	let base = 0;
	/** How much of `buffer` the scanner has already seen. */
	let scanned = 0;
	let ended = false;

	function flush(length: number): void {
		if (length <= 0) {
			return;
		}

		const text = buffer.slice(0, length);
		const offset = base;

		const t = tokenizer(
			{
				css: text,
				unicodeRangesAllowed,
			},
			{
				onParseError: (error) => {
					error.sourceStart += offset;
					error.sourceEnd += offset;
					onParseError?.(error);
				},
			},
		);

		while (!t.endOfFile()) {
			const token = t.nextToken();
			token[2] += offset;
			token[3] += offset;
			onToken(token);
		}

		buffer = buffer.slice(length);
		base += length;
		scanned -= length;
	}

	return {
		write(chunk: string): void {
			if (ended) {
				throw new Error('write() after end()');
			}

			if (!chunk.length) {
				return;
			}

			buffer += chunk;

			// Restarting the tokenizer is cheapest, and every flush stays self-contained,
			// at the end of a top-level rule or statement.
			let cut = 0;
			scanner.scan(buffer, scanned, (offset, depth) => {
				if (depth === 0) {
					cut = offset;
				}
			});
			scanned = buffer.length;

			flush(cut);
		},

		end(): void {
			if (ended) {
				return;
			}

			ended = true;
			flush(buffer.length);
			onToken([TokenType.EOF, '', -1, -1, undefined]);
		},
	};
}
