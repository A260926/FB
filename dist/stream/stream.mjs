                                                    
                                                      
import { TokenType } from '../interfaces/token.mjs';
import { tokenizer } from '../tokenizer.mjs';

/**
 * A push-based tokenizer for CSS that arrives in pieces (network responses, file streams, build pipelines).
 */
                                  
	                                       
	                           
	                                                                                         
	            
 

/**
 * Upper bound on the text kept between two flushes.
 *
 * A flush can only happen at a token boundary, so an open comment, string or url token,
 * or a run with no `;`/`{`/`}`, can keep more than this buffered; ordinary stylesheets
 * stay close to this number of code units regardless of total input size.
 */
const MAX_BUFFERED = 1 << 16;

/**
 * Create a streaming tokenizer.
 *
 * The tokens (and parse errors) emitted over all `write` calls and the final `end` call
 * are the same as `tokenize({ css: <all chunks joined> })` would produce,
 * with offsets relative to the start of the whole input.
 */
export function streamTokenizer(
	input   
		                               
	 ,
	options   
		                                   
		                                           
	 ,
)                  {
	const unicodeRangesAllowed = input.unicodeRangesAllowed ?? false;
	const onToken = options.onToken;
	const onParseError = options.onParseError;

	/** Text received but not tokenized yet. */
	let buffer = '';
	/** Offset of `buffer[0]` in the whole input. */
	let base = 0;
	let ended = false;

	/**
	 * Find how much of `buffer` ends at a safe token boundary.
	 *
	 * Rather than guessing from the raw code points whether a position is inside a comment,
	 * string or url token, this asks the real tokenizer. A `;`, `{` or `}` is always emitted as
	 * its own single-code-point token and never as part of another token, so the position right
	 * after one is independently tokenizable: the prefix up to it produces exactly the same
	 * tokens as in the full input, and the remainder can be tokenized afresh when more text
	 * arrives. This makes the result identical for every chunking, including one-code-unit chunks.
	 *
	 * The latest boundary at or before {@link MAX_BUFFERED} is preferred so memory stays bounded;
	 * when the whole buffered prefix past the cap has no earlier boundary (one very large token),
	 * the first available boundary is used instead.
	 */
	function findSafeCut(text        )         {
		let withinCap = 0;
		let firstBeyondCap = 0;

		// Probe with the streaming tokenizer so no token array is retained, even for a very large token.
		const probe = tokenizer({ css: text, unicodeRangesAllowed });
		while (!probe.endOfFile()) {
			const token = probe.nextToken();
			if (
				token[0] !== TokenType.Semicolon &&
				token[0] !== TokenType.OpenCurly &&
				token[0] !== TokenType.CloseCurly
			) {
				continue;
			}

			// These tokens span exactly one code point, so end + 1 is the position after it.
			const position = token[3] + 1;
			if (position <= MAX_BUFFERED) {
				withinCap = position;
			} else if (firstBeyondCap === 0) {
				firstBeyondCap = position;
			}
		}

		if (withinCap > 0) {
			return withinCap;
		}

		return text.length > MAX_BUFFERED ? firstBeyondCap : 0;
	}

	function flush(length        )       {
		if (length <= 0) {
			return;
		}

		let text = buffer.slice(0, length);
		const offset = base;

		// A flush at a token boundary always ends in an ASCII `;`, `{` or `}`, so the only flush
		// whose last code unit can be a high surrogate is the final one, at end(): there the
		// surrogate is genuinely the last code unit of the whole input. Slices and concatenations
		// can keep a reference to the storage that follows them, where a low surrogate may make the
		// tokenizer treat that terminal surrogate as half of a pair; flatten to give it a string on
		// which the surrogate is really terminal, matching tokenize() on the joined input.
		const lastCodeUnit = text.charCodeAt(text.length - 1);
		if (lastCodeUnit >= 0xd800 && lastCodeUnit <= 0xdbff) {
			text = text.split('').join('');
		}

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
	}

	return {
		write(chunk        )       {
			if (ended) {
				throw new Error('write() after end()');
			}

			if (!chunk.length) {
				return;
			}

			buffer += chunk;
			flush(findSafeCut(buffer));
		},

		end()       {
			if (ended) {
				return;
			}

			ended = true;
			flush(buffer.length);
			onToken([TokenType.EOF, '', -1, -1, undefined]);
		},
	};
}
