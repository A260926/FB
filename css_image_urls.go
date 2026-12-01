// Copyright (c) 2014, David Kitchen <david@buro9.com>
//
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
// * Redistributions of source code must retain the above copyright notice, this
//   list of conditions and the following disclaimer.
//
// * Redistributions in binary form must reproduce the above copyright notice,
//   this list of conditions and the following disclaimer in the documentation
//   and/or other materials provided with the distribution.
//
// * Neither the name of the organisation (Microcosm) nor the names of its
//   contributors may be used to endorse or promote products derived from
//   this software without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
// DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
// FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
// DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
// SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
// CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
// OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

package bluemonday

import (
	"math/big"
	"strconv"
	"strings"
	"unicode/utf8"

	douceurcss "github.com/aymerick/douceur/css"
	"github.com/aymerick/douceur/parser"
)

// This file implements the CSS image URL handling that is enabled by
// Policy.AllowCSSImageURLs.
//
// The values of the CSS properties background-image, border-image-source and
// list-style-image are tokenized and parsed as CSS images: the keyword
// "none", a single url(...), or an image-set(...) of url(...) or string
// candidates, each candidate optionally followed by a resolution and a
// type(...) descriptor in either order. background-image additionally
// accepts a top level comma separated list of those values. Every image
// address is checked against the URL policy of the Policy, exactly as a HTML
// link URL would be, and the value is rebuilt from the validated tokens in a
// normalized form. Only inline styles are considered; no image is fetched
// and no browser behaviour is invoked.

// parseStyleDeclarations parses the declarations of a style attribute. When
// tolerant is false this behaves exactly like parser.ParseDeclarations. When
// tolerant is true, declarations that were completed before a lexical error
// are kept and the remainder of the input is discarded, because the next
// declaration boundary can no longer be determined reliably.
func parseStyleDeclarations(value string, tolerant bool) ([]*douceurcss.Declaration, error) {
	if !tolerant {
		return parser.ParseDeclarations(value)
	}
	decs, _ := parser.NewParser(value).ParseDeclarations()
	return decs, nil
}

// isCSSImageProperty reports whether the CSS property is one of the image
// properties handled in CSS image URL mode.
func isCSSImageProperty(property string) bool {
	switch property {
	case "background-image", "border-image-source", "list-style-image":
		return true
	}
	return false
}

// cssImageValueAllowed reports whether the already normalized value of a CSS
// image property is permitted by the style policies of the policy. Every
// image address in the value has already been checked against the URL policy
// at this point, so a permissive handler cannot bypass the per-address
// checks.
func (p *Policy) cssImageValueAllowed(sps map[string][]stylePolicy, property, value string) bool {
	matches := func(spl []stylePolicy) bool {
		for _, sp := range spl {
			switch {
			case sp.handler != nil:
				// The default handler recognizes the image syntax in
				// this mode: the value has already been validated and
				// normalized by the CSS image parser.
				if sp.isDefault || sp.handler(value) {
					return true
				}
			case len(sp.enum) > 0:
				if stringInSlice(value, sp.enum) {
					return true
				}
			case sp.regexp != nil:
				if sp.regexp.MatchString(value) {
					return true
				}
			}
		}
		return false
	}
	if spl, ok := sps[property]; ok && matches(spl) {
		return true
	}
	if spl, ok := p.globalStyles[property]; ok && matches(spl) {
		return true
	}
	return false
}

// sanitizeCSSImageValue parses the value of a CSS image property, checks
// every image address against the URL policy of the policy and rebuilds a
// normalized value from the validated tokens. It returns false when the
// value does not match the grammar or when any address is rejected, in which
// case the whole declaration is removed.
func (p *Policy) sanitizeCSSImageValue(property, value string) (string, bool) {
	tokens, ok := lexCSSValue(value)
	if !ok {
		return "", false
	}
	pr := &cssImageParser{tokens: tokens, policy: p}
	var layers []cssImageLayer
	for {
		layer, ok := pr.parseLayer()
		if !ok {
			return "", false
		}
		layers = append(layers, layer)
		if property != "background-image" {
			// border-image-source and list-style-image accept a single
			// layer only.
			break
		}
		if pr.peek().kind != cssTokenComma {
			break
		}
		pr.next()
	}
	if pr.peek().kind != cssTokenEOF {
		return "", false
	}
	return buildCSSImageValue(layers), true
}

// Tokenizer -----------------------------------------------------------------

type cssTokenKind int

const (
	cssTokenError cssTokenKind = iota
	cssTokenEOF
	cssTokenIdent
	cssTokenFunction
	cssTokenString
	cssTokenURL
	cssTokenDimension
	cssTokenNumber
	cssTokenComma
	cssTokenLeftParen
	cssTokenRightParen
	cssTokenDelim
)

// cssToken is a single CSS token. value holds the decoded identifier for
// ident and function tokens, the decoded content for string and url tokens,
// and the number text for dimension and number tokens. unit holds the
// decoded unit identifier of a dimension token. exponent reports that the
// number used exponent notation, which is not permitted in resolutions.
type cssToken struct {
	kind     cssTokenKind
	value    string
	unit     string
	exponent bool
}

type cssLexer struct {
	input string
	pos   int
}

func isCSSWhitespace(c byte) bool {
	switch c {
	case ' ', '\t', '\n', '\r', '\f':
		return true
	}
	return false
}

// isCSSControl reports whether c is a control character that is not CSS
// whitespace. A bare control character reaching the CSS token layer is a
// lexical error.
func isCSSControl(c byte) bool {
	return c < 0x20 && !isCSSWhitespace(c) || c == 0x7f
}

func isCSSDigit(c byte) bool { return c >= '0' && c <= '9' }

func isCSSHexDigit(c byte) bool {
	return isCSSDigit(c) || c >= 'a' && c <= 'f' || c >= 'A' && c <= 'F'
}

func isCSSIdentStart(c byte) bool {
	return c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z' || c == '_' || c >= 0x80
}

func isCSSIdentChar(c byte) bool {
	return isCSSIdentStart(c) || isCSSDigit(c) || c == '-'
}

// validEscapeAt reports whether a backslash at position i starts a valid CSS
// escape.
func (l *cssLexer) validEscapeAt(i int) bool {
	if i+1 >= len(l.input) {
		return false
	}
	c := l.input[i+1]
	return c != '\n' && c != '\r' && c != '\f'
}

// consumeEscape consumes a CSS escape starting at the backslash at the
// current position and returns the decoded rune. Escapes are decoded exactly
// once.
func (l *cssLexer) consumeEscape() (rune, bool) {
	l.pos++ // the backslash
	if l.pos >= len(l.input) {
		return 0, false
	}
	c := l.input[l.pos]
	if c == '\n' || c == '\r' || c == '\f' {
		return 0, false
	}
	if isCSSHexDigit(c) {
		start := l.pos
		for l.pos < len(l.input) && l.pos-start < 6 && isCSSHexDigit(l.input[l.pos]) {
			l.pos++
		}
		code, err := strconv.ParseUint(l.input[start:l.pos], 16, 32)
		if err != nil {
			return 0, false
		}
		// A single whitespace character following a hexadecimal escape is
		// part of the escape and is consumed.
		if l.pos < len(l.input) && isCSSWhitespace(l.input[l.pos]) {
			if l.input[l.pos] == '\r' && l.pos+1 < len(l.input) && l.input[l.pos+1] == '\n' {
				l.pos += 2
			} else {
				l.pos++
			}
		}
		if code == 0 || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF) {
			return '�', true
		}
		return rune(code), true
	}
	r, size := utf8.DecodeRuneInString(l.input[l.pos:])
	l.pos += size
	return r, true
}

// consumeString consumes a string token; the current position is the opening
// quote.
func (l *cssLexer) consumeString(quote byte, sb *strings.Builder) bool {
	l.pos++ // opening quote
	for {
		if l.pos >= len(l.input) {
			return false // unclosed string
		}
		c := l.input[l.pos]
		switch {
		case c == quote:
			l.pos++
			return true
		case c == '\n' || c == '\r' || c == '\f':
			return false // bad string
		case isCSSControl(c):
			return false // bare control character
		case c == '\\':
			if l.pos+1 < len(l.input) &&
				(l.input[l.pos+1] == '\n' || l.input[l.pos+1] == '\r' || l.input[l.pos+1] == '\f') {
				// A backslash followed by a newline is a line
				// continuation and produces nothing.
				l.pos++
				if l.input[l.pos] == '\r' && l.pos+1 < len(l.input) && l.input[l.pos+1] == '\n' {
					l.pos += 2
				} else {
					l.pos++
				}
				continue
			}
			r, ok := l.consumeEscape()
			if !ok {
				return false
			}
			sb.WriteRune(r)
		default:
			sb.WriteByte(c)
			l.pos++
		}
	}
}

// consumeURL consumes an unquoted url token; the current position is just
// after "url(".
func (l *cssLexer) consumeURL(sb *strings.Builder) bool {
	// Leading whitespace is not part of the address.
	for l.pos < len(l.input) && isCSSWhitespace(l.input[l.pos]) {
		l.pos++
	}
	for {
		if l.pos >= len(l.input) {
			return false // unclosed url
		}
		c := l.input[l.pos]
		switch {
		case c == ')':
			l.pos++
			return true
		case isCSSWhitespace(c):
			for l.pos < len(l.input) && isCSSWhitespace(l.input[l.pos]) {
				l.pos++
			}
			if l.pos >= len(l.input) || l.input[l.pos] != ')' {
				return false // junk after whitespace inside url()
			}
			l.pos++
			return true
		case c == '"' || c == '\'' || c == '(':
			return false // bad url
		case isCSSControl(c):
			return false // bare control character
		case c == '\\':
			r, ok := l.consumeEscape()
			if !ok {
				return false
			}
			sb.WriteRune(r)
		default:
			sb.WriteByte(c)
			l.pos++
		}
	}
}

// consumeIdentName consumes an identifier name and appends the decoded name
// to sb.
func (l *cssLexer) consumeIdentName(sb *strings.Builder) bool {
	for l.pos < len(l.input) {
		c := l.input[l.pos]
		if isCSSIdentChar(c) {
			sb.WriteByte(c)
			l.pos++
			continue
		}
		if c == '\\' {
			if !l.validEscapeAt(l.pos) {
				return false
			}
			r, ok := l.consumeEscape()
			if !ok {
				return false
			}
			sb.WriteRune(r)
			continue
		}
		return true
	}
	return true
}

// consumeIdentLike consumes an identifier and, when directly followed by
// "(", turns it into a function token or a url token. Function names are
// interpreted after decoding escapes, so an escaped name is equivalent to
// its decoded form.
func (l *cssLexer) consumeIdentLike() (cssToken, bool) {
	var sb strings.Builder
	if !l.consumeIdentName(&sb) {
		return cssToken{}, false
	}
	name := sb.String()
	if l.pos >= len(l.input) || l.input[l.pos] != '(' {
		return cssToken{kind: cssTokenIdent, value: name}, true
	}
	l.pos++ // consume (
	if strings.EqualFold(name, "url") {
		// url( introduces a quoted string (function token) or an
		// unquoted url token.
		for l.pos < len(l.input) && isCSSWhitespace(l.input[l.pos]) {
			l.pos++
		}
		if l.pos < len(l.input) && (l.input[l.pos] == '"' || l.input[l.pos] == '\'') {
			return cssToken{kind: cssTokenFunction, value: name}, true
		}
		var usb strings.Builder
		if !l.consumeURL(&usb) {
			return cssToken{}, false
		}
		return cssToken{kind: cssTokenURL, value: usb.String()}, true
	}
	return cssToken{kind: cssTokenFunction, value: name}, true
}

// startsIdentAt reports whether a CSS identifier could start at position i.
func (l *cssLexer) startsIdentAt(i int) bool {
	if i >= len(l.input) {
		return false
	}
	c := l.input[i]
	if isCSSIdentStart(c) {
		return true
	}
	if c == '-' {
		if i+1 >= len(l.input) {
			return false
		}
		c2 := l.input[i+1]
		return isCSSIdentStart(c2) || c2 == '-' || c2 == '\\' && l.validEscapeAt(i+1)
	}
	if c == '\\' {
		return l.validEscapeAt(i)
	}
	return false
}

// startsNumberAt reports whether a CSS number starts at position i.
func (l *cssLexer) startsNumberAt(i int) bool {
	c := l.input[i]
	if isCSSDigit(c) {
		return true
	}
	if c == '+' || c == '-' {
		if i+1 < len(l.input) {
			c2 := l.input[i+1]
			if isCSSDigit(c2) {
				return true
			}
			if c2 == '.' && i+2 < len(l.input) && isCSSDigit(l.input[i+2]) {
				return true
			}
		}
		return false
	}
	if c == '.' && i+1 < len(l.input) && isCSSDigit(l.input[i+1]) {
		return true
	}
	return false
}

// consumeNumber consumes a CSS number, an optional exponent (which is
// rejected later) and an optional unit, producing a dimension or number
// token.
func (l *cssLexer) consumeNumber() (cssToken, bool) {
	start := l.pos
	if l.input[l.pos] == '+' || l.input[l.pos] == '-' {
		l.pos++
	}
	for l.pos < len(l.input) && isCSSDigit(l.input[l.pos]) {
		l.pos++
	}
	if l.pos+1 < len(l.input) && l.input[l.pos] == '.' && isCSSDigit(l.input[l.pos+1]) {
		l.pos++
		for l.pos < len(l.input) && isCSSDigit(l.input[l.pos]) {
			l.pos++
		}
	}
	numEnd := l.pos
	exponent := false
	if l.pos < len(l.input) && (l.input[l.pos] == 'e' || l.input[l.pos] == 'E') {
		save := l.pos
		l.pos++
		if l.pos < len(l.input) && (l.input[l.pos] == '+' || l.input[l.pos] == '-') {
			l.pos++
		}
		if l.pos < len(l.input) && isCSSDigit(l.input[l.pos]) {
			exponent = true
			for l.pos < len(l.input) && isCSSDigit(l.input[l.pos]) {
				l.pos++
			}
		} else {
			l.pos = save
		}
	}
	tok := cssToken{kind: cssTokenNumber, value: l.input[start:numEnd], exponent: exponent}
	if l.startsIdentAt(l.pos) {
		var usb strings.Builder
		if !l.consumeIdentName(&usb) {
			return cssToken{}, false
		}
		tok.kind = cssTokenDimension
		tok.unit = usb.String()
	}
	return tok, true
}

// next returns the next CSS token of the value. Whitespace and comments only
// act as token boundaries and are not returned.
func (l *cssLexer) next() cssToken {
	for l.pos < len(l.input) {
		c := l.input[l.pos]
		if isCSSWhitespace(c) {
			l.pos++
			continue
		}
		if c == '/' && l.pos+1 < len(l.input) && l.input[l.pos+1] == '*' {
			end := strings.Index(l.input[l.pos+2:], "*/")
			if end < 0 {
				return cssToken{kind: cssTokenError} // unclosed comment
			}
			l.pos += 2 + end + 2
			continue
		}
		break
	}
	if l.pos >= len(l.input) {
		return cssToken{kind: cssTokenEOF}
	}
	c := l.input[l.pos]
	if isCSSControl(c) {
		return cssToken{kind: cssTokenError} // bare control character
	}
	switch {
	case c == '"' || c == '\'':
		var sb strings.Builder
		if !l.consumeString(c, &sb) {
			return cssToken{kind: cssTokenError}
		}
		return cssToken{kind: cssTokenString, value: sb.String()}
	case c == ',':
		l.pos++
		return cssToken{kind: cssTokenComma}
	case c == '(':
		l.pos++
		return cssToken{kind: cssTokenLeftParen}
	case c == ')':
		l.pos++
		return cssToken{kind: cssTokenRightParen}
	case l.startsNumberAt(l.pos):
		tok, ok := l.consumeNumber()
		if !ok {
			return cssToken{kind: cssTokenError}
		}
		return tok
	case l.startsIdentAt(l.pos):
		tok, ok := l.consumeIdentLike()
		if !ok {
			return cssToken{kind: cssTokenError}
		}
		return tok
	default:
		// Any other character is a delimiter token which the grammar
		// rejects.
		l.pos++
		return cssToken{kind: cssTokenDelim, value: string(c)}
	}
}

// lexCSSValue tokenizes a CSS declaration value. A lexical error anywhere in
// the value invalidates the whole declaration.
func lexCSSValue(value string) ([]cssToken, bool) {
	lexer := &cssLexer{input: value}
	var tokens []cssToken
	for {
		tok := lexer.next()
		if tok.kind == cssTokenError {
			return nil, false
		}
		if tok.kind == cssTokenEOF {
			break
		}
		tokens = append(tokens, tok)
	}
	return tokens, true
}

// Parser --------------------------------------------------------------------

const (
	cssLayerNone = iota
	cssLayerURL
	cssLayerImageSet
)

// cssImageLayer is one validated image layer of a CSS image property value.
type cssImageLayer struct {
	kind       int
	address    string
	candidates []cssImageCandidate
}

// cssImageCandidate is one validated candidate of an image-set().
type cssImageCandidate struct {
	address    string
	hasRes     bool
	resOut     string
	resolution *big.Rat
	hasType    bool
	mimeType   string
}

// key identifies a candidate for duplicate detection: candidates of one
// image-set that share a resolution and a MIME type are duplicates. A
// missing resolution defaults to 1dppx, a missing type is distinct from any
// written type, and MIME types compare ASCII case-insensitively.
func (c cssImageCandidate) key() string {
	resolution := "1"
	if c.hasRes {
		resolution = c.resolution.RatString()
	}
	typed := "0"
	if c.hasType {
		typed = "1"
	}
	return resolution + "\x00" + typed + "\x00" + strings.ToLower(c.mimeType)
}

type cssImageParser struct {
	tokens []cssToken
	pos    int
	policy *Policy
}

func (pr *cssImageParser) peek() cssToken {
	if pr.pos >= len(pr.tokens) {
		return cssToken{kind: cssTokenEOF}
	}
	return pr.tokens[pr.pos]
}

func (pr *cssImageParser) next() cssToken {
	tok := pr.peek()
	pr.pos++
	return tok
}

// checkAddress runs a single image address through the URL policy of the
// policy, exactly as a HTML link URL would be checked, and returns the
// address that is written back into the document.
func (pr *cssImageParser) checkAddress(address string) (string, bool) {
	return pr.policy.validURL(address)
}

// parseURLSpec parses and URL-checks a url(...) address, in either the
// unquoted or the quoted form.
func (pr *cssImageParser) parseURLSpec() (string, bool) {
	tok := pr.next()
	switch {
	case tok.kind == cssTokenURL:
		return pr.checkAddress(tok.value)
	case tok.kind == cssTokenFunction && strings.EqualFold(tok.value, "url"):
		if pr.peek().kind != cssTokenString {
			return "", false
		}
		address := pr.next().value
		if pr.next().kind != cssTokenRightParen {
			return "", false
		}
		return pr.checkAddress(address)
	}
	return "", false
}

// parseLayer parses one image layer: none, url(...) or image-set(...).
func (pr *cssImageParser) parseLayer() (cssImageLayer, bool) {
	tok := pr.peek()
	switch {
	case tok.kind == cssTokenIdent && strings.EqualFold(tok.value, "none"):
		pr.next()
		return cssImageLayer{kind: cssLayerNone}, true
	case tok.kind == cssTokenURL ||
		(tok.kind == cssTokenFunction && strings.EqualFold(tok.value, "url")):
		address, ok := pr.parseURLSpec()
		if !ok {
			return cssImageLayer{}, false
		}
		return cssImageLayer{kind: cssLayerURL, address: address}, true
	case tok.kind == cssTokenFunction && strings.EqualFold(tok.value, "image-set"):
		return pr.parseImageSet()
	}
	return cssImageLayer{}, false
}

// parseImageSet parses image-set( candidate, ... ); nested image-set, var()
// and any other image function are rejected by parseCandidate.
func (pr *cssImageParser) parseImageSet() (cssImageLayer, bool) {
	pr.next() // consume image-set(
	layer := cssImageLayer{kind: cssLayerImageSet}
	seen := make(map[string]bool)
	for {
		candidate, ok := pr.parseCandidate()
		if !ok {
			return cssImageLayer{}, false
		}
		key := candidate.key()
		if seen[key] {
			// A duplicate candidate with the same resolution and MIME
			// type invalidates the whole declaration.
			return cssImageLayer{}, false
		}
		seen[key] = true
		layer.candidates = append(layer.candidates, candidate)
		switch pr.next().kind {
		case cssTokenComma:
			continue
		case cssTokenRightParen:
			return layer, true
		default:
			return cssImageLayer{}, false
		}
	}
}

// parseCandidate parses one image-set candidate: a url(...) or a CSS string
// address, followed by an optional resolution and an optional type(CSS
// string) descriptor in either order.
func (pr *cssImageParser) parseCandidate() (cssImageCandidate, bool) {
	var candidate cssImageCandidate
	tok := pr.peek()
	switch {
	case tok.kind == cssTokenURL ||
		(tok.kind == cssTokenFunction && strings.EqualFold(tok.value, "url")):
		address, ok := pr.parseURLSpec()
		if !ok {
			return candidate, false
		}
		candidate.address = address
	case tok.kind == cssTokenString:
		pr.next()
		address, ok := pr.checkAddress(tok.value)
		if !ok {
			return candidate, false
		}
		candidate.address = address
	default:
		return candidate, false
	}
	// Optional descriptors: a resolution and a type(), in either order. A
	// repeated descriptor is left in the token stream and rejected by the
	// caller as an unexpected token.
	for {
		tok := pr.peek()
		if tok.kind == cssTokenDimension && !candidate.hasRes {
			resolution, ok := parseCSSResolution(tok)
			if !ok {
				return candidate, false
			}
			candidate.hasRes = true
			candidate.resolution = resolution
			candidate.resOut = tok.value + strings.ToLower(tok.unit)
			pr.next()
			continue
		}
		if tok.kind == cssTokenFunction && strings.EqualFold(tok.value, "type") && !candidate.hasType {
			pr.next()
			if pr.peek().kind != cssTokenString {
				return candidate, false
			}
			candidate.mimeType = pr.next().value
			candidate.hasType = true
			if pr.next().kind != cssTokenRightParen {
				return candidate, false
			}
			continue
		}
		break
	}
	return candidate, true
}

// cssResolutionUnits maps resolution units to their factor in dppx. 1in is
// exactly 2.54cm and exactly 96px, so 1dpcm is exactly 4800/127 dppx.
var cssResolutionUnits = map[string]*big.Rat{
	"x":    big.NewRat(1, 1),
	"dppx": big.NewRat(1, 1),
	"dpi":  big.NewRat(1, 96),
	"dpcm": big.NewRat(4800, 127),
}

// parseCSSResolution validates a dimension token as a resolution and returns
// its value in dppx as an exact decimal rational. Zero and negative values,
// non-finite values and exponent notation are rejected.
func parseCSSResolution(tok cssToken) (*big.Rat, bool) {
	if tok.exponent {
		return nil, false
	}
	factor, ok := cssResolutionUnits[strings.ToLower(tok.unit)]
	if !ok {
		return nil, false
	}
	num := tok.value
	if strings.HasPrefix(num, "-") {
		return nil, false
	}
	num = strings.TrimPrefix(num, "+")
	value, ok := new(big.Rat).SetString(num)
	if !ok || value.Sign() <= 0 {
		return nil, false
	}
	return new(big.Rat).Mul(value, factor), true
}

// buildCSSImageValue rebuilds a normalized value from the validated layers:
// every address is written as a double quoted url(...), CSS strings are
// escaped, and candidates are written as address, resolution, type in that
// order.
func buildCSSImageValue(layers []cssImageLayer) string {
	parts := make([]string, 0, len(layers))
	for _, layer := range layers {
		switch layer.kind {
		case cssLayerNone:
			parts = append(parts, "none")
		case cssLayerURL:
			parts = append(parts, `url("`+escapeCSSString(layer.address)+`")`)
		case cssLayerImageSet:
			candidates := make([]string, 0, len(layer.candidates))
			for _, candidate := range layer.candidates {
				var sb strings.Builder
				sb.WriteString(`url("`)
				sb.WriteString(escapeCSSString(candidate.address))
				sb.WriteString(`")`)
				if candidate.hasRes {
					sb.WriteString(" ")
					sb.WriteString(candidate.resOut)
				}
				if candidate.hasType {
					sb.WriteString(` type("`)
					sb.WriteString(escapeCSSString(candidate.mimeType))
					sb.WriteString(`")`)
				}
				candidates = append(candidates, sb.String())
			}
			parts = append(parts, "image-set("+strings.Join(candidates, ", ")+")")
		}
	}
	return strings.Join(parts, ", ")
}

// escapeCSSString escapes a string for inclusion in a double quoted CSS
// string.
func escapeCSSString(s string) string {
	var sb strings.Builder
	for _, r := range s {
		switch {
		case r == '"' || r == '\\':
			sb.WriteByte('\\')
			sb.WriteRune(r)
		case r < 0x20 || r == 0x7f:
			sb.WriteByte('\\')
			sb.WriteString(strconv.FormatInt(int64(r), 16))
			sb.WriteByte(' ')
		default:
			sb.WriteRune(r)
		}
	}
	return sb.String()
}
