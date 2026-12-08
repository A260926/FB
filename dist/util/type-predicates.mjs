                                                                                                                                                                                                                                                                                                                                                                                                                                                                   
import { TokenType } from '../interfaces/token.mjs';

const tokenTypes = Object.values(TokenType);

/**
 * Assert that a given value has the general structure of a CSS token:
 * 1. is an array.
 * 2. has at least four items.
 * 3. has a known token type.
 * 4. has a string representation.
 * 5. has a start position.
 * 6. has an end position.
 */
export function isToken(x     )                { // eslint-disable-line @typescript-eslint/no-explicit-any
	if (!Array.isArray(x)) {
		return false;
	}

	if (x.length < 4) {
		return false;
	}

	if (!tokenTypes.includes(x[0]             )) {
		return false;
	}

	if (typeof x[1] !== 'string') {
		return false;
	}

	if (typeof x[2] !== 'number') {
		return false;
	}

	if (typeof x[3] !== 'number') {
		return false;
	}

	return true;
}

/**
 * Assert that a token is a numeric token
 */
export function isTokenNumeric(x                  )                    {
	if (!x) return false;

	switch (x[0]) {
		case TokenType.Dimension:
		case TokenType.Number:
		case TokenType.Percentage:
			return true;
		default:
			return false;
	}
}

/**
 * Assert that a token is a whitespace or comment token
 */
export function isTokenWhiteSpaceOrComment(x                  )                                      {
	if (!x) return false;

	switch (x[0]) {
		case TokenType.Whitespace:
		case TokenType.Comment:
			return true;
		default:
			return false;
	}
}

export function isTokenAtKeyword(x                  )                      {
	return !!x && x[0] === TokenType.AtKeyword;
}
export function isTokenBadString(x                  )                      {
	return !!x && x[0] === TokenType.BadString;
}
export function isTokenBadURL(x                  )                   {
	return !!x && x[0] === TokenType.BadURL;
}
export function isTokenCDC(x                  )                {
	return !!x && x[0] === TokenType.CDC;
}
export function isTokenCDO(x                  )                {
	return !!x && x[0] === TokenType.CDO;
}
export function isTokenColon(x                  )                  {
	return !!x && x[0] === TokenType.Colon;
}
export function isTokenComma(x                  )                  {
	return !!x && x[0] === TokenType.Comma;
}
export function isTokenComment(x                  )                    {
	return !!x && x[0] === TokenType.Comment;
}
export function isTokenDelim(x                  )                  {
	return !!x && x[0] === TokenType.Delim;
}
export function isTokenDimension(x                  )                      {
	return !!x && x[0] === TokenType.Dimension;
}
export function isTokenEOF(x                  )                {
	return !!x && x[0] === TokenType.EOF;
}
export function isTokenFunction(x                  )                     {
	return !!x && x[0] === TokenType.Function;
}
export function isTokenHash(x                  )                 {
	return !!x && x[0] === TokenType.Hash;
}
export function isTokenIdent(x                  )                  {
	return !!x && x[0] === TokenType.Ident;
}
export function isTokenNumber(x                  )                   {
	return !!x && x[0] === TokenType.Number;
}
export function isTokenPercentage(x                  )                       {
	return !!x && x[0] === TokenType.Percentage;
}
export function isTokenSemicolon(x                  )                      {
	return !!x && x[0] === TokenType.Semicolon;
}
export function isTokenString(x                  )                   {
	return !!x && x[0] === TokenType.String;
}
export function isTokenURL(x                  )                {
	return !!x && x[0] === TokenType.URL;
}
export function isTokenWhitespace(x                  )                       {
	return !!x && x[0] === TokenType.Whitespace;
}
export function isTokenOpenParen(x                  )                      {
	return !!x && x[0] === TokenType.OpenParen;
}
export function isTokenCloseParen(x                  )                       {
	return !!x && x[0] === TokenType.CloseParen;
}
export function isTokenOpenSquare(x                  )                       {
	return !!x && x[0] === TokenType.OpenSquare;
}
export function isTokenCloseSquare(x                  )                        {
	return !!x && x[0] === TokenType.CloseSquare;
}
export function isTokenOpenCurly(x                  )                      {
	return !!x && x[0] === TokenType.OpenCurly;
}
export function isTokenCloseCurly(x                  )                       {
	return !!x && x[0] === TokenType.CloseCurly;
}
export function isTokenUnicodeRange(x                  )                         {
	return !!x && x[0] === TokenType.UnicodeRange;
}
