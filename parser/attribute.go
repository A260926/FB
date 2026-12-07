package parser

import "regexp"

// rgxAttributeCondition matches the optional "? condition" suffix that may
// follow a tag attribute, e.g. [value=row.Value] ? row.
var rgxAttributeCondition = regexp.MustCompile(`^\s*\?\s*(.*)$`)

// isAttributeNameByte reports whether b may appear in an attribute name.
// This mirrors the historical name character class [\w\-:@.].
func isAttributeNameByte(b byte) bool {
	return b == '-' || b == ':' || b == '.' || b == '@' || b == '_' ||
		(b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z') || (b >= '0' && b <= '9')
}

func skipAttributeSpaces(buf string, p int) int {
	for p < len(buf) && (buf[p] == ' ' || buf[p] == '\t') {
		p++
	}
	return p
}

// skipQuotedLiteral returns the index just past the closing quote of the
// string literal starting at p (buf[p] is the quote byte). Backslash escapes
// are honored for double-quoted and rune literals.
func skipQuotedLiteral(buf string, p int) int {
	quote := buf[p]
	p++
	for p < len(buf) {
		if (quote == '"' || quote == '\'') && buf[p] == '\\' && p+1 < len(buf) {
			p += 2
			continue
		}
		if buf[p] == quote {
			return p + 1
		}
		p++
	}
	return p
}

// scanAttributeBracket scans one attribute token from the beginning of the
// remaining line buffer. Unlike a single regular expression it balances nested
// square brackets (so expression values such as
// `title=rows?[Counter.Next()].Title` reach the real outer closing bracket)
// and ignores bracket characters inside string literals.
func (s *scanner) scanAttributeBracket() *token {
	buf := s.buffer
	if len(buf) == 0 || buf[0] != '[' {
		return nil
	}

	p := 1
	nameStart := p
	for p < len(buf) && isAttributeNameByte(buf[p]) {
		p++
	}
	if p == nameStart {
		return nil
	}
	name := buf[nameStart:p]
	p = skipAttributeSpaces(buf, p)

	content := ""
	mode := "raw"

	if p < len(buf) && buf[p] == '=' {
		p++
		p = skipAttributeSpaces(buf, p)

		quotedFull := false
		if p < len(buf) && (buf[p] == '"' || buf[p] == '\'' || buf[p] == '`') {
			// A quoted token counts as a literal attribute value only when it
			// is the whole value (the closing quote is followed by the outer
			// ']'). Otherwise the value is an expression that happens to start
			// with a string literal, e.g. ["$ per "+kwh].
			qEnd := skipQuotedLiteral(buf, p)
			afterQuote := skipAttributeSpaces(buf, qEnd)
			if afterQuote < len(buf) && buf[afterQuote] == ']' {
				quotedFull = true
				content = buf[p+1 : qEnd-1]
				// Historical behavior: a non-empty quoted value is emitted as
				// raw attribute text; an empty quoted value ([name=""]) is
				// compiled as an expression so it renders as empty.
				if content == "" {
					mode = "expression"
				} else {
					mode = "raw"
				}
				p = afterQuote
			}
		}

		if !quotedFull {
			// Unquoted (or quote-prefixed expression) value: scan to the
			// attribute's own closing ']', balancing nested brackets and
			// skipping string literals.
			depth := 1
			valueStart := p
			for p < len(buf) {
				ch := buf[p]
				if ch == '"' || ch == '\'' || ch == '`' {
					p = skipQuotedLiteral(buf, p)
					continue
				}
				if ch == '[' {
					depth++
				} else if ch == ']' {
					depth--
					if depth == 0 {
						break
					}
				}
				p++
			}
			if p >= len(buf) {
				return nil
			}
			content = buf[valueStart:p]
			mode = "expression"
			// p points at the outer closing ']'.
		}
	}

	p = skipAttributeSpaces(buf, p)
	if p >= len(buf) || buf[p] != ']' {
		return nil
	}
	p++ // consume the outer closing ']'

	condition := ""
	if m := rgxAttributeCondition.FindStringSubmatch(buf[p:]); m != nil {
		condition = m[1]
		p += len(m[0])
	}

	s.consume(p)
	return &token{
		Kind:  tokAttribute,
		Value: name,
		Data: map[string]string{
			"Content":   content,
			"Mode":      mode,
			"Condition": condition,
		},
	}
}
