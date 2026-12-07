package parser

import "strings"

// SplitArgs splits a comma separated argument list while respecting quoted
// strings (single, double and backtick quoted), escaped quotes and nested
// parentheses / brackets / braces. Commas inside strings or nested calls are
// never treated as separators.
//
// The returned fragments are trimmed of surrounding whitespace and keep their
// original quoting, so they can be parsed as Amber / Go expressions later.
func SplitArgs(input string) []string {
	args := make([]string, 0)
	var current strings.Builder

	runes := []rune(input)
	depth := 0
	quote := rune(0)

	flush := func() {
		arg := strings.TrimSpace(current.String())
		if arg != "" {
			args = append(args, arg)
		}
		current.Reset()
	}

	for i := 0; i < len(runes); i++ {
		r := runes[i]

		if quote != 0 {
			current.WriteRune(r)
			if r == '\\' && i+1 < len(runes) {
				// Keep the escaped character together with its backslash.
				current.WriteRune(runes[i+1])
				i++
				continue
			}
			if r == quote {
				quote = 0
			}
			continue
		}

		switch r {
		case '"', '\'', '`':
			quote = r
			current.WriteRune(r)
		case '(', '[', '{':
			depth++
			current.WriteRune(r)
		case ')', ']', '}':
			if depth > 0 {
				depth--
			}
			current.WriteRune(r)
		case ',':
			if depth == 0 {
				flush()
				continue
			}
			current.WriteRune(r)
		default:
			current.WriteRune(r)
		}
	}

	flush()
	return args
}
