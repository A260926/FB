import {
	APOSTROPHE,
	ASTERISK,
	LEFT_CURLY_BRACKET,
	LEFT_PARENTHESIS,
	QUOTATION_MARK,
	REVERSE_SOLIDUS,
	RIGHT_CURLY_BRACKET,
	RIGHT_PARENTHESIS,
	SEMICOLON,
	SOLIDUS,
} from '../code-points/code-points';
import { isIdentCodePoint, isNewLine, isWhitespace } from '../code-points/ranges';

const MODE_DEFAULT = 0;
const MODE_COMMENT = 1;
const MODE_STRING = 2;
const MODE_URL_START = 3;
const MODE_URL = 4;

/**
 * Called for every position right after a top-level `;`, `{` or `}`.
 * `depth` is the block nesting depth after that code point.
 */
export type BoundaryCallback = (offset: number, depth: number) => void;

export interface BoundaryScanner {
	/**
	 * Continue scanning `text` from `from` up to its end.
	 * `text` must start with the text that was passed before (minus whatever the caller dropped
	 * and accounted for in `from`).
	 */
	scan(text: string, from: number, onBoundary: BoundaryCallback): void,
}

/**
 * A light pre-scanner for the streaming tokenizer.
 *
 * It follows just enough of the CSS tokenization rules to know whether a position is
 * inside a comment, a string or a url token. Positions right after a `;`, `{` or `}`
 * outside of those constructs are token boundaries that do not depend on any later input.
 *
 * @see https://www.w3.org/TR/2021/CRD-css-syntax-3-20211224/#tokenization
 */
export function createBoundaryScanner(): BoundaryScanner {
	let mode = MODE_DEFAULT;
	let quote = 0;
	let depth = 0;

	function isUrlFunction(text: string, openParen: number): boolean {
		if (openParen < 3) {
			return false;
		}

		if (text.slice(openParen - 3, openParen).toLowerCase() !== 'url') {
			return false;
		}

		if (openParen === 3) {
			return true;
		}

		const before = text.charCodeAt(openParen - 4);
		return !isIdentCodePoint(before) && before !== REVERSE_SOLIDUS;
	}

	return {
		scan(text: string, from: number, onBoundary: BoundaryCallback): void {
			let escaped = false;

			for (let i = from; i < text.length; i++) {
				const c = text.charCodeAt(i);

				if (escaped) {
					escaped = false;
					continue;
				}

				switch (mode) {
					case MODE_COMMENT:
						if (c === ASTERISK && text.charCodeAt(i + 1) === SOLIDUS) {
							mode = MODE_DEFAULT;
							i++;
						}
						break;

					case MODE_STRING:
						if (c === REVERSE_SOLIDUS) {
							escaped = true;
						} else if (c === quote || isNewLine(c)) {
							mode = MODE_DEFAULT;
						}
						break;

					case MODE_URL_START:
						if (isWhitespace(c)) {
							break;
						}

						if (c === QUOTATION_MARK || c === APOSTROPHE) {
							// `url("...")` is a function token with a string argument.
							mode = MODE_STRING;
							quote = c;
							break;
						}

						mode = MODE_URL;
						i--;
						break;

					case MODE_URL:
						if (c === REVERSE_SOLIDUS) {
							escaped = true;
						} else if (c === RIGHT_PARENTHESIS) {
							mode = MODE_DEFAULT;
						}
						break;

					default:
						if (c === REVERSE_SOLIDUS) {
							escaped = true;
						} else if (c === SOLIDUS && text.charCodeAt(i + 1) === ASTERISK) {
							mode = MODE_COMMENT;
							i++;
						} else if (c === QUOTATION_MARK || c === APOSTROPHE) {
							mode = MODE_STRING;
							quote = c;
						} else if (c === LEFT_PARENTHESIS && isUrlFunction(text, i)) {
							mode = MODE_URL_START;
						} else if (c === LEFT_CURLY_BRACKET) {
							depth++;
							onBoundary(i + 1, depth);
						} else if (c === RIGHT_CURLY_BRACKET) {
							if (depth > 0) {
								depth--;
							}
							onBoundary(i + 1, depth);
						} else if (c === SEMICOLON) {
							onBoundary(i + 1, depth);
						}
						break;
				}
			}
		},
	};
}
