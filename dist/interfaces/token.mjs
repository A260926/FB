/* eslint-disable @typescript-eslint/no-empty-object-type */

/**
 * All possible CSS token types
 */
export const TokenType = Object.freeze({
	Comment: 'comment',
	AtKeyword: 'at-keyword-token',
	BadString: 'bad-string-token',
	BadURL: 'bad-url-token',
	CDC: 'CDC-token',
	CDO: 'CDO-token',
	Colon: 'colon-token',
	Comma: 'comma-token',
	Delim: 'delim-token',
	Dimension: 'dimension-token',
	EOF: 'EOF-token',
	Function: 'function-token',
	Hash: 'hash-token',
	Ident: 'ident-token',
	Number: 'number-token',
	Percentage: 'percentage-token',
	Semicolon: 'semicolon-token',
	String: 'string-token',
	URL: 'url-token',
	Whitespace: 'whitespace-token',
	OpenParen: '(-token',
	CloseParen: ')-token',
	OpenSquare: '[-token',
	CloseSquare: ']-token',
	OpenCurly: '{-token',
	CloseCurly: '}-token',
	UnicodeRange: 'unicode-range-token',
});

/**
 * The type of number token
 * Either `integer` or `number`
 */
export const NumberType = Object.freeze({
	Integer: 'integer',
	Number: 'number',
});

/**
 * The type of hash token
 */
export const HashType = Object.freeze({
	Unrestricted: 'unrestricted',
	ID: 'id',
});

                                                                    
	   
	                                                         
	   
	             
     
                                                                                
                                                                          
                                                                    
                                                                    
                                                                        
                                                                        
                                                                            
                                                            
	   
	                       
	   
	             
     
                                                                    
	   
	                     
	   
	              
	   
	                           
	   
	             
	   
	                        
	   
	                
	   
	                                                   
	                                                                                          
	   
	                          
     
                                                                    
                                                                  
	   
	                                                        
	   
	             
     
                                                          
	   
	                                                    
	   
	              
	   
	                 
	   
	              
     
                                                            
	   
	                             
	   
	             
     
                                                              
	   
	                     
	   
	              
	   
	                        
	   
	                
	   
	                                                   
	                                                                                      
	   
	                          
     
                                                                      
	   
                     
   
	              
	   
	                                                   
	                                                                                        
	   
	                          
     
                                                                                
                                                              
	   
	                                                                      
	   
	             
     
                                                        
	   
	                                                                       
	   
	             
     
                                                                                  

                                                                                
                                                                                  
                                                                                  
                                                                                    
                                                                                
                                                                                  

                                                                          
	                     
	                  
     

/**
 * The union of all possible CSS tokens
 */
                                       
	                
	             
	          
	          
	            
	            
	              
	            
	                
	          
	               
	           
	            
	             
	                 
	                
	             
	          
	                 
	                
	                 
	                 
	                  
	                
	                 
	                  

/**
 * The union of all possible CSS tokens that represent a numeric value
 */
                          
	                
	             
	                

/**
 * The CSS Token interface
 *
 * @remarks
 * CSS Tokens are fully typed and have a strict structure.
 * This makes it easier to iterate and analyze a token stream.
 *
 * The string representation and the parsed value are stored separately for many token types.
 * It is always assumed that the string representation will be used when stringifying, while the parsed value should be used when analyzing tokens.
 */
                                                                                       
	   
	                    
	   
	     
	   
	                           
	  
	           
	                                                       
	                                               
	  
	                                                                                                   
	                                          
	   
	          
	   
	                                   
	   
	          
	   
	                                 
	   
	          
	   
	             
	  
	           
	                                             
	                                                                   
	  
	                                                             
	                                                                              
	   
	     
 

/**
 * Get the mirror variant type of a given token type
 *
 * @example
 *
 * ```js
 * const input = TokenType.OpenParen;
 * const output = mirrorVariantType(input);
 *
 * console.log(output); // TokenType.CloseParen
 * ```
 */
export function mirrorVariantType(type           )                   {
	switch (type) {
		case TokenType.OpenParen:
			return TokenType.CloseParen;
		case TokenType.CloseParen:
			return TokenType.OpenParen;

		case TokenType.OpenCurly:
			return TokenType.CloseCurly;
		case TokenType.CloseCurly:
			return TokenType.OpenCurly;

		case TokenType.OpenSquare:
			return TokenType.CloseSquare;
		case TokenType.CloseSquare:
			return TokenType.OpenSquare;

		default:
			return null;
	}
}

/**
 * Get the mirror variant of a given token
 *
 * @example
 *
 * ```js
 * const input = [TokenType.OpenParen, '(', 0, 1, undefined];
 * const output = mirrorVariant(input);
 *
 * console.log(output); // [TokenType.CloseParen, ')', -1, -1, undefined]
 * ```
 */
export function mirrorVariant(token          )                  {
	switch (token[0]) {
		case TokenType.OpenParen:
			return [TokenType.CloseParen, ')', -1, -1, undefined];
		case TokenType.CloseParen:
			return [TokenType.OpenParen, '(', -1, -1, undefined];

		case TokenType.OpenCurly:
			return [TokenType.CloseCurly, '}', -1, -1, undefined];
		case TokenType.CloseCurly:
			return [TokenType.OpenCurly, '{', -1, -1, undefined];

		case TokenType.OpenSquare:
			return [TokenType.CloseSquare, ']', -1, -1, undefined];
		case TokenType.CloseSquare:
			return [TokenType.OpenSquare, '[', -1, -1, undefined];

		default:
			return null;
	}
}
