/**
 * Tokenize CSS following the {@link https://drafts.csswg.org/css-syntax/#tokenization | CSS Syntax Level 3 specification}.
 *
 * @remarks
 * The tokenizing and parsing tools provided by CSS Tools are designed to be low level and generic with strong ties to their respective specifications.
 *
 * Any analysis or mutation of CSS source code should be done with the least powerful tool that can accomplish the task.
 * For many applications it is sufficient to work with tokens.
 * For others you might need to use {@link https://github.com/csstools/postcss-plugins/tree/main/packages/css-parser-algorithms | @csstools/css-parser-algorithms} or a more specific parser.
 *
 * @example
 * Tokenize a string of CSS into an array of tokens:
 * ```js
 * import { tokenize } from '@csstools/css-tokenizer';
 *
 * const myCSS = `@media only screen and (min-width: 768rem) {
 * 	.foo {
 * 		content: 'Some content!' !important;
 * 	}
 * }
 * `;
 *
 * const tokens = tokenize({
 * 	css: myCSS,
 * });
 *
 * console.log(tokens);
 * ```
 *
 * @packageDocumentation
 */
export { ParseError, ParseErrorWithToken, ParseErrorMessage } from './interfaces/error.mjs';
export { cloneTokens } from './util/clone-tokens.mjs';
export { stringify } from './stringify.mjs';
export { tokenize, tokenizer } from './tokenizer.mjs';
export { streamTokenizer } from './stream/stream.mjs';
                                                       

export {
	HashType,
	NumberType,
	TokenType,
	mirrorVariant,
	mirrorVariantType,
} from './interfaces/token.mjs';

             
	         
	             
	      
	               
	               
	            
	         
	         
	                
	                
	                 
	           
	           
	             
	           
	               
	         
	              
	          
	           
	            
	               
	               
	                
	                
	               
	            
	         
	                  
	                
                            

export {
	mutateIdent,
	mutateUnit,
} from './util/mutations.mjs';

export {
	isTokenNumeric,
	isToken,
	isTokenAtKeyword,
	isTokenBadString,
	isTokenBadURL,
	isTokenCDC,
	isTokenCDO,
	isTokenCloseCurly,
	isTokenCloseParen,
	isTokenCloseSquare,
	isTokenColon,
	isTokenComma,
	isTokenComment,
	isTokenDelim,
	isTokenDimension,
	isTokenEOF,
	isTokenFunction,
	isTokenHash,
	isTokenIdent,
	isTokenNumber,
	isTokenOpenCurly,
	isTokenOpenParen,
	isTokenOpenSquare,
	isTokenPercentage,
	isTokenSemicolon,
	isTokenString,
	isTokenURL,
	isTokenUnicodeRange,
	isTokenWhitespace,
	isTokenWhiteSpaceOrComment,
} from './util/type-predicates.mjs';
