package jet

import (
	"fmt"
	"strings"
	"text/template"
)

// htmlState is the coarse HTML parsing state used by contextual autoescaping.
// It intentionally only models the constructs Jet supports for dynamic
// interpolation (text, quoted attribute values, full URLs and URL query
// values); everything else is rejected when it contains dynamic output.
type htmlState uint8

const (
	htmlStateText htmlState = iota
	htmlStateTagName
	htmlStateTag
	htmlStateAttrName
	htmlStateAfterAttrName
	htmlStateBeforeAttrValue
	htmlStateAttrValueDQ
	htmlStateAttrValueSQ
	htmlStateAttrValueUnquoted
	htmlStateComment
	htmlStateRawText // contents of <script> or <style>
)

// urlPart tracks where inside a URL attribute value we currently are. Only
// a fully dynamic value (urlPartStart with no static non-whitespace content)
// and an interpolation inside a query parameter value (urlPartQueryValue) are
// supported.
type urlPart uint8

const (
	urlPartStart urlPart = iota
	urlPartPath
	urlPartQueryName
	urlPartQueryValue
	urlPartFragment
)

// ActionKind tells the runtime which escaping procedure to apply to a
// dynamic interpolation at the current position.
type ActionKind uint8

const (
	// ActionEscapeHTML HTML-escapes the value (text and quoted attributes).
	ActionEscapeHTML ActionKind = iota
	// ActionFullURL sanitizes an explicit URL scheme, then HTML-escapes.
	ActionFullURL
	// ActionQueryValue percent-encodes the value as a query parameter value,
	// then HTML-escapes it.
	ActionQueryValue
)

type htmlContext struct {
	state htmlState

	tagName     string // lower-cased, currently parsed tag name
	closingTag  bool
	selfClosing bool

	attrName  string // lower-cased attribute name
	attrIsURL bool

	urlPart      urlPart
	urlSeenNonWS bool
	urlFullUsed  bool

	rawTag string // lower-cased script/style
}

func newHTMLContext() htmlContext {
	return htmlContext{state: htmlStateText}
}

func isHTMLSpace(b byte) bool {
	switch b {
	case ' ', '\t', '\n', '\r', '\f':
		return true
	}
	return false
}

func isTagNameByte(b byte) bool {
	if b >= 'a' && b <= 'z' || b >= 'A' && b <= 'Z' || b >= '0' && b <= '9' {
		return true
	}
	switch b {
	case '-', '_', ':', '.':
		return true
	}
	return false
}

func isURLAttrName(name string) bool {
	switch name {
	case "href", "src", "action":
		return true
	}
	return false
}

func isEventAttrName(name string) bool {
	return len(name) > 2 && strings.HasPrefix(name, "on")
}

func (c *htmlContext) beginAttr(name string) {
	c.attrName = strings.ToLower(name)
	c.attrIsURL = false
	c.urlPart = urlPartStart
	c.urlSeenNonWS = false
	c.urlFullUsed = false
}

// ensureAttrURL re-derives URL-ness from the complete attribute name just
// before its value starts (names are assembled byte by byte).
func (c *htmlContext) ensureAttrURL() {
	c.attrIsURL = isURLAttrName(c.attrName)
}

func (c *htmlContext) resetAttr() {
	c.attrName = ""
	c.attrIsURL = false
	c.urlPart = urlPartStart
	c.urlSeenNonWS = false
	c.urlFullUsed = false
}

func (c *htmlContext) beginTag(closing bool) {
	c.state = htmlStateTagName
	c.tagName = ""
	c.closingTag = closing
	c.selfClosing = false
	c.resetAttr()
}

func (c *htmlContext) finishTag() {
	name := c.tagName
	closing := c.closingTag
	selfClosing := c.selfClosing
	c.tagName = ""
	c.closingTag = false
	c.selfClosing = false
	c.resetAttr()
	if !closing && !selfClosing && (name == "script" || name == "style") {
		c.state = htmlStateRawText
		c.rawTag = name
		return
	}
	c.state = htmlStateText
	c.rawTag = ""
}

// consumeStaticText advances the HTML context over a static text node. Static
// content is allowed in every state; only static content following a complete
// URL interpolation is rejected because it could turn a relative URL into
// one with an attacker-controlled scheme suffix.
func (c *htmlContext) consumeStaticText(text []byte) string {
	i := 0
	for i < len(text) {
		b := text[i]
		switch c.state {
		case htmlStateText:
			if b != '<' {
				i++
				continue
			}
			// Comment start?
			if i+4 <= len(text) && string(text[i:i+4]) == "<!--" {
				c.state = htmlStateComment
				i += 4
				continue
			}
			if i+1 < len(text) && text[i+1] == '/' {
				c.beginTag(true)
				i += 2
				continue
			}
			c.beginTag(false)
			i++
			continue

		case htmlStateTagName:
			switch {
			case b == '>':
				c.finishTag()
				i++
			case b == '/' && c.closingTag && c.tagName == "":
				// and </...> malformed, just accept
				i++
			case b == '/':
				c.selfClosing = true
				c.state = htmlStateTag
				i++
			case isHTMLSpace(b):
				c.state = htmlStateTag
				i++
			case isTagNameByte(b):
				c.tagName += string(b)
				i++
			default:
				// A '<' that was not followed by a tag name. Treat the
				// construct as text rather than guessing; dynamic output in
				// this position is rejected because the state is still
				// tag-name-ish.
				c.state = htmlStateText
			}

		case htmlStateTag:
			switch {
			case b == '>':
				c.finishTag()
				i++
			case b == '/':
				c.selfClosing = true
				i++
			case isHTMLSpace(b):
				i++
			case isTagNameByte(b):
				c.beginAttr(string(b))
				c.state = htmlStateAttrName
				i++
			default:
				// Skip unknown punctuation inside a tag; static content is
				// never treated as dynamic here.
				i++
			}

		case htmlStateAttrName:
			switch {
			case b == '=':
				c.state = htmlStateBeforeAttrValue
				i++
			case b == '>':
				c.finishTag()
				i++
			case b == '/':
				c.state = htmlStateTag
				i++
			case isHTMLSpace(b):
				c.state = htmlStateAfterAttrName
				i++
			case isTagNameByte(b):
				c.attrName += strings.ToLower(string(b))
				i++
			default:
				c.state = htmlStateAfterAttrName
			}

		case htmlStateAfterAttrName:
			switch {
			case b == '=':
				c.state = htmlStateBeforeAttrValue
				i++
			case b == '>':
				c.finishTag()
				i++
			case b == '/':
				c.state = htmlStateTag
				i++
			case isHTMLSpace(b):
				i++
			default:
				c.beginAttr(string(b))
				c.state = htmlStateAttrName
				i++
			}

		case htmlStateBeforeAttrValue:
			switch {
			case b == '"':
				c.ensureAttrURL()
				c.state = htmlStateAttrValueDQ
				i++
			case b == '\'':
				c.ensureAttrURL()
				c.state = htmlStateAttrValueSQ
				i++
			case b == '>':
				c.finishTag()
				i++
			case isHTMLSpace(b):
				i++
			default:
				c.ensureAttrURL()
				c.state = htmlStateAttrValueUnquoted
				// do not consume: let the unquoted-value case handle it
			}

		case htmlStateAttrValueDQ, htmlStateAttrValueSQ:
			quote := byte('"')
			if c.state == htmlStateAttrValueSQ {
				quote = '\''
			}
			if b == quote {
				c.state = htmlStateTag
				c.resetAttr()
				i++
				continue
			}
			if c.attrIsURL {
				if msg := c.consumeURLChar(b); msg != "" {
					return msg
				}
			}
			i++

		case htmlStateAttrValueUnquoted:
			switch {
			case b == '>':
				c.finishTag()
				i++
			case isHTMLSpace(b):
				c.state = htmlStateTag
				c.resetAttr()
				i++
			default:
				if c.attrIsURL {
					if msg := c.consumeURLChar(b); msg != "" {
						return msg
					}
				}
				i++
			}

		case htmlStateComment:
			if i+3 <= len(text) && string(text[i:i+3]) == "-->" {
				c.state = htmlStateText
				i += 3
				continue
			}
			i++

		case htmlStateRawText:
			needle := "</" + c.rawTag
			lower := strings.ToLower(string(text[i:]))
			idx := strings.Index(lower, needle)
			if idx < 0 {
				return ""
			}
			j := i + idx + len(needle)
			for j < len(text) && isHTMLSpace(text[j]) {
				j++
			}
			if j < len(text) && text[j] == '>' {
				j++
			}
			c.state = htmlStateText
			c.rawTag = ""
			i = j
		}
	}
	return ""
}

func (c *htmlContext) consumeURLChar(b byte) string {
	if c.urlFullUsed {
		if isHTMLSpace(b) {
			return ""
		}
		return "static content after a complete URL interpolation is not allowed"
	}
	if isHTMLSpace(b) {
		return ""
	}
	c.urlSeenNonWS = true
	switch c.urlPart {
	case urlPartStart:
		switch b {
		case '?':
			// Everything after '?' starts as a parameter name; only after '='
			// may a dynamic interpolation appear.
			c.urlPart = urlPartQueryName
		case '#':
			c.urlPart = urlPartFragment
		default:
			c.urlPart = urlPartPath
		}
	case urlPartPath:
		switch b {
		case '?':
			c.urlPart = urlPartQueryName
		case '#':
			c.urlPart = urlPartFragment
		}
	case urlPartQueryName:
		switch b {
		case '&':
			c.urlPart = urlPartQueryName
		case '=':
			c.urlPart = urlPartQueryValue
		case '#':
			c.urlPart = urlPartFragment
		}
	case urlPartQueryValue:
		switch b {
		case '&':
			c.urlPart = urlPartQueryName
		case '#':
			c.urlPart = urlPartFragment
		}
	case urlPartFragment:
	}
	return ""
}

// beginAction decides how a dynamic interpolation at the current position
// must be escaped. It is called before the expression is evaluated. The
// escaped output never changes the HTML state: a full URL interpolation marks
// the attribute as complete, and anything after it is static-only (checked by
// consumeStaticText).
func (c *htmlContext) beginAction() (ActionKind, string) {
	switch c.state {
	case htmlStateText:
		return ActionEscapeHTML, ""

	case htmlStateAttrValueDQ, htmlStateAttrValueSQ:
		if c.attrIsURL {
			if c.urlFullUsed {
				return 0, "dynamic output is not allowed after a complete URL interpolation"
			}
			if !c.urlSeenNonWS && c.urlPart == urlPartStart {
				// A whitespace-only prefix still yields a complete URL value.
				c.urlFullUsed = true
				c.urlSeenNonWS = true
				return ActionFullURL, ""
			}
			if c.urlPart == urlPartQueryValue {
				return ActionQueryValue, ""
			}
			return 0, fmt.Sprintf("dynamic output is not allowed in URL attribute %q outside a full URL value or a query parameter value", c.attrName)
		}
		if isEventAttrName(c.attrName) {
			return 0, fmt.Sprintf("dynamic output is not allowed in event handler attribute %q", c.attrName)
		}
		if c.attrName == "style" {
			return 0, "dynamic output is not allowed in a style attribute"
		}
		return ActionEscapeHTML, ""

	case htmlStateAttrValueUnquoted:
		return 0, "dynamic output is not allowed in an unquoted attribute value"

	case htmlStateTagName:
		return 0, "dynamic output is not allowed in an HTML tag name"

	case htmlStateAttrName, htmlStateAfterAttrName, htmlStateBeforeAttrValue, htmlStateTag:
		return 0, "dynamic output is not allowed in an HTML tag or attribute name position"

	case htmlStateComment:
		return 0, "dynamic output is not allowed inside an HTML comment"

	case htmlStateRawText:
		return 0, fmt.Sprintf("dynamic output is not allowed inside <%s> content", c.rawTag)
	}
	return 0, "dynamic output is not allowed in the current HTML context"
}

// consumeDynamicAction advances the HTML state for an interpolation that is
// escaped by contextual autoescaping. The value is inert for HTML structure
// (it is escaped or sanitized), so it never changes any state except marking
// a complete URL interpolation as used.
func (c *htmlContext) consumeDynamicAction(kind ActionKind) {
	if kind == ActionFullURL {
		c.urlFullUsed = true
	}
}

// escapeContextualAction transforms a value for the HTML context selected by
// beginAction. Complete URLs are checked for a safe scheme before attribute
// escaping; query parameter values are percent-encoded by UTF-8 byte first
// and then attribute escaped.
func escapeContextualAction(raw []byte, kind ActionKind) []byte {
	switch kind {
	case ActionFullURL:
		raw = []byte(sanitizeURL(string(raw)))
	case ActionQueryValue:
		raw = percentEncodeQueryValue(raw)
	}
	return []byte(template.HTMLEscapeString(string(raw)))
}

func sanitizeURL(s string) string {
	i := strings.IndexByte(s, ':')
	if i >= 0 && !strings.ContainsAny(s[:i], "/?#") {
		switch strings.ToLower(s[:i]) {
		case "http", "https", "mailto":
		default:
			return "#ZgotmplZ"
		}
	}
	return s
}

// percentEncodeQueryValue implements form/query value escaping as required by
// contextual autoescaping: unreserved characters (alphanumerics and -._~) are
// kept, spaces become %20 and everything else is percent-encoded byte-wise.
func percentEncodeQueryValue(raw []byte) []byte {
	out := make([]byte, 0, len(raw)*3)
	for _, b := range raw {
		switch {
		case b >= 'a' && b <= 'z',
			b >= 'A' && b <= 'Z',
			b >= '0' && b <= '9',
			b == '-', b == '.', b == '_', b == '~':
			out = append(out, b)
		case b == ' ':
			out = append(out, '%', '2', '0')
		default:
			out = append(out, '%', upperHex(b>>4), upperHex(b&0x0f))
		}
	}
	return out
}

func upperHex(v byte) byte {
	if v < 10 {
		return '0' + v
	}
	return 'A' + v - 10
}

func (c htmlContext) String() string {
	switch c.state {
	case htmlStateText:
		return "text"
	case htmlStateAttrValueDQ, htmlStateAttrValueSQ:
		if c.attrIsURL {
			return fmt.Sprintf("URL attribute %q", c.attrName)
		}
		return fmt.Sprintf("quoted attribute %q", c.attrName)
	case htmlStateAttrValueUnquoted:
		return "unquoted attribute"
	case htmlStateComment:
		return "HTML comment"
	case htmlStateRawText:
		return c.rawTag + " content"
	case htmlStateTagName:
		return "tag name"
	default:
		return "tag structure"
	}
}
