package amber

import (
	"fmt"
	"reflect"
	"sort"
	"strconv"
	"strings"
)

// This file implements optional navigation expressions:
//
//	value?.Name          optional member access (string-keyed map / exported struct field)
//	value?[key]          optional index (string-keyed map / array / slice)
//	value?.Label(args)   optional bound method call
//
// The amber expression is rewritten into ordinary html/template actions. Each
// navigation step gets its own temporary variable; an optional step is wrapped
// in a guard so that its index expressions and method arguments are only
// evaluated when the receiver is reachable. A skipped step carries the
// navMissing marker through the remaining chain guards; the marker is
// normalized to nil at the chain boundary, so a skipped chain renders as an
// empty string, is false in {{if}}, and ranges zero times.
//
// A value that was successfully fetched but happens to be nil (for example a
// nil *Owner field) is NOT the skip marker: a following plain (.Field / [key])
// step keeps strict access and reports the real type error. Parentheses end the
// propagation region because a parenthesized chain is compiled as a regular
// sub-expression of the surrounding Go expression.

// navMissingMarker is the internal "this chain step was skipped" state. It is
// never exposed to Execute callers: compileNavChain finishes every chain with
// __amber_nav_finish, which turns the marker into nil.
type navMissingMarker struct{}

var navMissing = navMissingMarker{}

// navIsMissing reports whether v is the internal skip marker.
func navIsMissing(v any) bool {
	_, ok := v.(navMissingMarker)
	return ok
}

// navPresent reports whether v is a reachable navigation receiver: neither the
// skip marker nor a nil interface, nor an interface/pointer/map/slice/chan/func
// holding a nil value.
func navPresent(v any) bool {
	if navIsMissing(v) || v == nil {
		return false
	}

	rv := reflect.ValueOf(v)
	switch rv.Kind() {
	case reflect.Interface, reflect.Pointer, reflect.Map, reflect.Slice, reflect.Chan, reflect.Func:
		return !rv.IsNil()
	default:
		return true
	}
}

// navFinish converts the skip marker to nil at a chain boundary. All other
// values pass through unchanged (including legitimately fetched nil values).
func navFinish(v any) any {
	if navIsMissing(v) {
		return nil
	}
	return v
}

// navRecover turns unexpected reflection failures into execution errors instead
// of panicking the template execution or returning an empty value.
func navRecover(err *error) {
	if r := recover(); r != nil {
		*err = fmt.Errorf("%v", r)
	}
}

// navMember implements value?.Name (optional=true) and the strict member
// access used across a parenthesis boundary such as (Chain?.Step).Name
// (optional=false). Optional access yields the skip marker for a nil-ish
// receiver or a missing string-map key. Strict access reports nil receivers,
// missing keys, unknown/unexported fields and unsupported types as errors.
func navMember(receiver any, name string, optional bool) (out any, err error) {
	defer navRecover(&err)

	if navIsMissing(receiver) {
		return navMissing, nil
	}
	if !navPresent(receiver) {
		if optional {
			return navMissing, nil
		}
		return nil, fmt.Errorf("strict member %q: receiver is nil or missing", name)
	}

	rv := reflect.ValueOf(receiver)
	for rv.Kind() == reflect.Pointer {
		if rv.IsNil() {
			if optional {
				return navMissing, nil
			}
			return nil, fmt.Errorf("strict member %q: nil pointer evaluating %s.%s", name, rv.Type(), name)
		}
		rv = rv.Elem()
	}

	switch rv.Kind() {
	case reflect.Map:
		keyType := rv.Type().Key()
		if keyType.Kind() != reflect.String {
			return nil, fmt.Errorf("member %q is not supported on map with key type %s (only string-keyed maps are supported)", name, keyType)
		}
		key := reflect.ValueOf(name).Convert(keyType)
		mv := rv.MapIndex(key)
		if !mv.IsValid() {
			if optional {
				return navMissing, nil
			}
			return nil, fmt.Errorf("strict member %q: map key %q not found", name, name)
		}
		return mv.Interface(), nil

	case reflect.Struct:
		field, ok := rv.Type().FieldByName(name)
		if !ok {
			return nil, fmt.Errorf("member %q: type %s has no field %q", name, rv.Type(), name)
		}
		if field.PkgPath != "" {
			return nil, fmt.Errorf("member %q: field %q of type %s is unexported", name, name, rv.Type())
		}
		fv := rv.FieldByIndex(field.Index)
		return fv.Interface(), nil

	default:
		return nil, fmt.Errorf("member %q is not supported on receiver of kind %s (want a string-keyed map or a struct)", name, rv.Kind())
	}
}

func navMemberOptional(receiver any, name string) (any, error) {
	return navMember(receiver, name, true)
}

func navMemberStrict(receiver any, name string) (any, error) {
	return navMember(receiver, name, false)
}

func navIsIntegerKind(k reflect.Kind) bool {
	switch k {
	case reflect.Int, reflect.Int8, reflect.Int16, reflect.Int32, reflect.Int64,
		reflect.Uint, reflect.Uint8, reflect.Uint16, reflect.Uint32, reflect.Uint64, reflect.Uintptr:
		return true
	}
	return false
}

// navIndex implements value?[key] (optional=true) and the strict plain
// value[key] suffix used inside a navigation chain (optional=false).
//
// Optional indexing supports string-keyed maps (string keys, missing key is a
// skip) and arrays/slices (integer indices, out of range is a skip). No
// string-to-integer conversion is performed. Strict indexing additionally
// supports arbitrary map key types and reports nil receivers, missing keys and
// out-of-range indices as errors.
func navIndex(receiver, key any, optional bool) (out any, err error) {
	defer navRecover(&err)

	if navIsMissing(receiver) {
		return navMissing, nil
	}

	if !navPresent(receiver) {
		if optional {
			return navMissing, nil
		}
		return nil, fmt.Errorf("index access on nil receiver")
	}

	rv := reflect.ValueOf(receiver)
	for rv.Kind() == reflect.Pointer {
		if rv.IsNil() {
			if optional {
				return navMissing, nil
			}
			return nil, fmt.Errorf("index access on nil pointer")
		}
		rv = rv.Elem()
	}

	kv := reflect.ValueOf(key)

	switch rv.Kind() {
	case reflect.Map:
		keyType := rv.Type().Key()

		if !optional && kv.Type().AssignableTo(keyType) {
			mv := rv.MapIndex(kv)
			if !mv.IsValid() {
				return nil, fmt.Errorf("map key %v not found", key)
			}
			return mv.Interface(), nil
		}

		if keyType.Kind() != reflect.String {
			return nil, fmt.Errorf("index is only supported on string-keyed maps for optional navigation, got map key type %s", keyType)
		}
		if kv.Kind() != reflect.String {
			return nil, fmt.Errorf("string-keyed map index requires a string key, got %s (no string-to-integer conversion)", kv.Kind())
		}
		mv := rv.MapIndex(kv.Convert(keyType))
		if !mv.IsValid() {
			if optional {
				return navMissing, nil
			}
			return nil, fmt.Errorf("map key %q not found", key)
		}
		return mv.Interface(), nil

	case reflect.Slice, reflect.Array:
		if !navIsIntegerKind(kv.Kind()) {
			return nil, fmt.Errorf("array/slice index requires an integer key, got %s (no string-to-integer conversion)", kv.Kind())
		}
		idx := kv.Int()
		if idx < 0 || int(idx) >= rv.Len() {
			if optional {
				return navMissing, nil
			}
			return nil, fmt.Errorf("index %d out of range for length %d", idx, rv.Len())
		}
		return rv.Index(int(idx)).Interface(), nil

	default:
		return nil, fmt.Errorf("index is not supported on receiver of kind %s (want a string-keyed map, array or slice)", rv.Kind())
	}
}

func navIndexOptional(receiver, key any) (any, error) {
	return navIndex(receiver, key, true)
}

func navIndexStrict(receiver, key any) (any, error) {
	return navIndex(receiver, key, false)
}

// ---------------------------------------------------------------------------
// Expression scanner / chain extraction
//
// The amber expression grammar is Go expression syntax plus the two optional
// navigation operators. We tokenize with awareness of string/rune literals and
// comments so that occurrences of "?.", "?[", commas or brackets inside string
// content are never mistaken for syntax.
// ---------------------------------------------------------------------------

type navTokenKind int

const (
	navTokPunct navTokenKind = iota
	navTokIdent
	navTokLiteral
)

type navToken struct {
	text  string
	start int
	end   int
	kind  navTokenKind
}

func isNavIdentStart(b byte) bool {
	return b == '$' || b == '_' ||
		(b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z')
}

func isNavIdentPart(b byte) bool {
	return isNavIdentStart(b) || (b >= '0' && b <= '9') || b == '-'
}

func isNavDigit(b byte) bool { return b >= '0' && b <= '9' }

func isNavNumberPart(b byte) bool {
	return isNavDigit(b) || b == '.' || b == '_' || b == 'x' || b == 'X' ||
		(b >= 'a' && b <= 'f') || (b >= 'A' && b <= 'F')
}

// skipNavString returns the byte index just past the literal starting at p
// (src[p] is the quote). Handles backslash escapes in double-quoted and rune
// literals; backtick raw strings have no escapes.
func skipNavString(src string, p int) int {
	quote := src[p]
	i := p + 1
	for i < len(src) {
		if (quote == '"' || quote == '\'') && src[i] == '\\' && i+1 < len(src) {
			i += 2
			continue
		}
		if src[i] == quote {
			return i + 1
		}
		i++
	}
	return i
}

func tokenizeNavExpr(src string) []navToken {
	tokens := make([]navToken, 0, 16)
	i := 0
	for i < len(src) {
		c := src[i]
		switch {
		case c == ' ' || c == '\t' || c == '\n' || c == '\r':
			i++
		case strings.HasPrefix(src[i:], "//"):
			i += 2
			for i < len(src) && src[i] != '\n' {
				i++
			}
		case strings.HasPrefix(src[i:], "/*"):
			i += 2
			for i < len(src) && !strings.HasPrefix(src[i:], "*/") {
				i++
			}
			if i < len(src) {
				i += 2
			}
		case c == '"' || c == '`' || c == '\'':
			start := i
			i = skipNavString(src, i)
			tokens = append(tokens, navToken{src[start:i], start, i, navTokLiteral})
		case isNavIdentStart(c):
			start := i
			i++
			for i < len(src) && isNavIdentPart(src[i]) {
				i++
			}
			tokens = append(tokens, navToken{src[start:i], start, i, navTokIdent})
		case isNavDigit(c):
			start := i
			i++
			for i < len(src) && isNavNumberPart(src[i]) {
				i++
			}
			tokens = append(tokens, navToken{src[start:i], start, i, navTokLiteral})
		default:
			tokens = append(tokens, navToken{src[i : i+1], i, i + 1, navTokPunct})
			i++
		}
	}
	return tokens
}

// matchNavBrackets pairs every opening bracket token with its closing token.
// String literals are single tokens, so brackets inside them are ignored.
func matchNavBrackets(tokens []navToken) map[int]int {
	match := make(map[int]int)
	stack := make([]int, 0)
	openers := map[string]bool{"(": true, "[": true, "{": true}
	closers := map[string]bool{")": true, "]": true, "}": true}

	for i, t := range tokens {
		if t.kind != navTokPunct {
			continue
		}
		if openers[t.text] {
			stack = append(stack, i)
		} else if closers[t.text] && len(stack) > 0 {
			op := stack[len(stack)-1]
			stack = stack[:len(stack)-1]
			match[op] = i
			match[i] = op
		}
	}
	return match
}

// splitNavArgs splits the argument source between the parenthesis tokens op
// and cl into raw argument strings, splitting only at top-level commas.
func splitNavArgs(src string, tokens []navToken, op, cl int) []string {
	args := make([]string, 0)
	argStart := tokens[op].end
	depth := 0

	for i := op + 1; i < cl; i++ {
		t := tokens[i]
		if t.kind != navTokPunct {
			continue
		}
		switch t.text {
		case "(", "[", "{":
			depth++
		case ")", "]", "}":
			if depth > 0 {
				depth--
			}
		case ",":
			if depth == 0 {
				args = append(args, strings.TrimSpace(src[argStart:t.start]))
				argStart = t.end
			}
		}
	}
	args = append(args, strings.TrimSpace(src[argStart:tokens[cl].start]))
	return args
}

type navStepKind int

const (
	navStepMember   navStepKind = iota // .Name / ?.Name (value access)
	navStepIndex                       // [key] / ?[key]
	navStepCall                        // .Name(args) / ?.Name(args)
	navStepFuncCall                    // (args) applied directly to the current value
)

type navStep struct {
	kind     navStepKind
	optional bool
	name     string
	indexSrc string
	args     []string
}

type navChain struct {
	start int
	end   int
	root  string
	steps []navStep
}

// parseNavChain builds the postfix chain containing the optional marker at
// markerIdx (the '?' token). It walks left across preceding postfix units to
// find the chain root and then consumes every consecutive postfix step.
func parseNavChain(src string, tokens []navToken, match map[int]int, markerIdx int) *navChain {
	cur := markerIdx - 1
	rootIdx := -1

	for cur >= 0 {
		t := tokens[cur]

		if t.kind == navTokIdent || t.kind == navTokLiteral {
			// A primary immediately preceded by '.' is the name of a
			// '.Name' selector step; consume that unit and keep walking left.
			if cur-1 >= 0 && tokens[cur-1].kind == navTokPunct && tokens[cur-1].text == "." {
				cur -= 2
				if cur < 0 {
					rootIdx = 0
				}
				continue
			}
			rootIdx = cur
			break
		}

		if t.kind == navTokPunct && (t.text == "]" || t.text == ")") {
			op, ok := match[cur]
			if !ok {
				rootIdx = cur
				break
			}
			// Consume the whole index/call/group region; continue with the
			// token immediately before its opening bracket.
			cur = op - 1
			if cur < 0 {
				rootIdx = 0
			}
			continue
		}

		if t.kind == navTokPunct && t.text == "?" {
			// The '?' introducer of an earlier optional step in the same
			// chain; skip it and continue toward the true root.
			cur--
			continue
		}

		rootIdx = cur + 1
		break
	}

	if rootIdx < 0 || rootIdx >= len(tokens) {
		return nil
	}

	chain := &navChain{}
	p := rootIdx

	rootTok := tokens[p]
	if rootTok.kind == navTokPunct && rootTok.text == "(" {
		// Parenthesized root primary, e.g. (GetProfile())?.Name.
		cl, ok := match[p]
		if !ok {
			return nil
		}
		chain.start = rootTok.start
		chain.root = src[rootTok.start:tokens[cl].end]
		p = cl + 1
	} else {
		chain.start = rootTok.start
		chain.root = rootTok.text
		p++
	}

	for p < len(tokens) {
		t := tokens[p]

		if t.kind == navTokPunct && t.text == "?" && p+1 < len(tokens) {
			next := tokens[p+1]
			if next.kind == navTokPunct && next.text == "." {
				p += 2 // consume '?', '.'
				if p >= len(tokens) || tokens[p].kind != navTokIdent {
					return nil
				}
				name := tokens[p].text
				p++
				step := navStep{kind: navStepMember, optional: true, name: name}
				if p < len(tokens) && tokens[p].kind == navTokPunct && tokens[p].text == "(" {
					cl, ok := match[p]
					if !ok {
						return nil
					}
					step.kind = navStepCall
					step.args = splitNavArgs(src, tokens, p, cl)
					p = cl + 1
				}
				chain.steps = append(chain.steps, step)
				continue
			}
			if next.kind == navTokPunct && next.text == "[" {
				op := p + 1
				cl, ok := match[op]
				if !ok {
					return nil
				}
				step := navStep{
					kind:     navStepIndex,
					optional: true,
					indexSrc: src[tokens[op].end:tokens[cl].start],
				}
				chain.steps = append(chain.steps, step)
				p = cl + 1
				continue
			}
		}

		if t.kind == navTokPunct && t.text == "." {
			p++ // consume '.'
			if p >= len(tokens) || tokens[p].kind != navTokIdent {
				return nil
			}
			name := tokens[p].text
			p++
			step := navStep{kind: navStepMember, name: name}
			if p < len(tokens) && tokens[p].kind == navTokPunct && tokens[p].text == "(" {
				cl, ok := match[p]
				if !ok {
					return nil
				}
				step.kind = navStepCall
				step.args = splitNavArgs(src, tokens, p, cl)
				p = cl + 1
			}
			chain.steps = append(chain.steps, step)
			continue
		}

		if t.kind == navTokPunct && t.text == "[" {
			cl, ok := match[p]
			if !ok {
				return nil
			}
			step := navStep{
				kind:     navStepIndex,
				indexSrc: src[tokens[p].end:tokens[cl].start],
			}
			chain.steps = append(chain.steps, step)
			p = cl + 1
			continue
		}

		if t.kind == navTokPunct && t.text == "(" {
			cl, ok := match[p]
			if !ok {
				return nil
			}
			step := navStep{
				kind: navStepFuncCall,
				args: splitNavArgs(src, tokens, p, cl),
			}
			chain.steps = append(chain.steps, step)
			p = cl + 1
			continue
		}

		break
	}

	if p <= rootIdx {
		return nil
	}
	chain.end = tokens[p-1].end
	if chain.end <= chain.start || len(chain.steps) == 0 {
		return nil
	}
	return chain
}

// findOutermostNavChains returns the maximal postfix chains containing an
// optional operator. Chains nested inside another chain's index/argument
// regions are omitted; their sub-expressions are compiled recursively through
// visitRawInterpolation. Duplicate spans (several markers in one chain) are
// collapsed.
func findOutermostNavChains(src string) []*navChain {
	tokens := tokenizeNavExpr(src)
	match := matchNavBrackets(tokens)

	bySpan := make(map[[2]int]*navChain)
	for i, t := range tokens {
		if t.kind != navTokPunct || t.text != "?" {
			continue
		}
		if i+1 >= len(tokens) {
			continue
		}
		next := tokens[i+1]
		if next.kind != navTokPunct || (next.text != "." && next.text != "[") {
			continue
		}
		chain := parseNavChain(src, tokens, match, i)
		if chain == nil {
			continue
		}
		key := [2]int{chain.start, chain.end}
		if _, exists := bySpan[key]; !exists {
			bySpan[key] = chain
		}
	}

	chains := make([]*navChain, 0, len(bySpan))
	for _, ch := range bySpan {
		chains = append(chains, ch)
	}

	outermost := chains[:0]
	for _, ch := range chains {
		nested := false
		for _, other := range chains {
			if ch == other {
				continue
			}
			if other.start <= ch.start && ch.end <= other.end &&
				(other.start < ch.start || ch.end < other.end) {
				nested = true
				break
			}
		}
		if !nested {
			outermost = append(outermost, ch)
		}
	}

	sort.Slice(outermost, func(i, j int) bool {
		return outermost[i].start < outermost[j].start
	})
	return outermost
}

// expandOptionalChains rewrites navigation chains in a raw amber expression
// into unique template variable references. The chain compilation emits the
// guarded template actions into c.buffer as a side effect. Expressions without
// optional navigation are returned untouched, preserving the original
// go/parser code path and generated output.
func (c *Compiler) expandOptionalChains(src string) string {
	chains := findOutermostNavChains(src)
	if len(chains) == 0 {
		return src
	}

	var rewritten strings.Builder
	last := 0
	for _, chain := range chains {
		rewritten.WriteString(src[last:chain.start])
		rewritten.WriteString(c.compileNavChain(chain))
		last = chain.end
	}
	rewritten.WriteString(src[last:])
	return rewritten.String()
}

// compileNavChain emits the sequential, guard-protected actions for one chain
// and returns the template variable name holding the normalized result.
func (c *Compiler) compileNavChain(chain *navChain) string {
	if c.navResultVars == nil {
		c.navResultVars = make(map[string]bool)
	}

	rootVar := c.tempvar()
	rootExpr := c.visitRawInterpolation(chain.root)
	c.write(`{{` + rootVar + ` := ` + rootExpr + `}}`)

	current := rootVar
	for _, step := range chain.steps {
		stepVar := c.tempvar()
		c.write(`{{` + stepVar + ` := __amber_nav_missing}}`)

		if step.optional {
			c.write(`{{if __amber_nav_present ` + current + `}}`)
		} else {
			c.write(`{{if not (__amber_nav_is_missing ` + current + `)}}`)
		}

		c.emitNavStep(stepVar, current, step)

		c.write(`{{end}}`)
		current = stepVar
	}

	resultVar := c.tempvar()
	c.write(`{{` + resultVar + ` := __amber_nav_finish ` + current + `}}`)
	c.navResultVars[resultVar] = true
	return resultVar
}

// emitNavStep writes the single assignment action for one chain step. Index
// keys and call arguments are compiled first (their own actions are emitted
// into the surrounding guard block) so every reached expression evaluates
// exactly once and in left-to-right order.
func (c *Compiler) emitNavStep(stepVar, current string, step navStep) {
	switch step.kind {
	case navStepMember:
		if step.optional {
			c.write(`{{` + stepVar + ` = __amber_nav_member_opt ` + current + ` ` + strconv.Quote(step.name) + `}}`)
		} else {
			c.write(`{{` + stepVar + ` = ` + current + `.` + step.name + `}}`)
		}

	case navStepIndex:
		keyExpr := c.visitRawInterpolation(step.indexSrc)
		helper := "__amber_nav_index_strict"
		if step.optional {
			helper = "__amber_nav_index_opt"
		}
		c.write(`{{` + stepVar + ` = ` + helper + ` ` + current + ` ` + keyExpr + `}}`)

	case navStepCall:
		argExprs := make([]string, 0, len(step.args))
		for _, arg := range step.args {
			argExprs = append(argExprs, c.visitRawInterpolation(arg))
		}
		// Native template method invocation keeps Go receiver binding and
		// propagates (T, error) failures through the template error chain.
		c.write(`{{` + stepVar + ` = ` + current + `.` + step.name)
		for _, arg := range argExprs {
			c.write(` ` + arg)
		}
		c.write(`}}`)

	case navStepFuncCall:
		argExprs := make([]string, 0, len(step.args))
		for _, arg := range step.args {
			argExprs = append(argExprs, c.visitRawInterpolation(arg))
		}
		c.write(`{{` + stepVar + ` = call ` + current)
		for _, arg := range argExprs {
			c.write(` ` + arg)
		}
		c.write(`}}`)
	}
}
