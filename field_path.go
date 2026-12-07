// Copyright 2016 Qiang Xue. All rights reserved.
// Use of this source code is governed by a MIT-style
// license that can be found in the LICENSE file.

package validation

import (
	"context"
	"encoding/json"
	"fmt"
	"reflect"
	"sort"
	"strconv"
	"strings"
	"unicode"
	"unicode/utf8"
)

// FieldLocation describes the concrete data location that a FieldPath rule is
// validating. A distinct FieldLocation is attached to the context of every
// concrete leaf, so a context-aware rule can inspect the current row instead of
// closing over a parent instance.
type FieldLocation struct {
	// Root is the root pointer passed to ValidateStruct or
	// ValidateStructWithContext.
	Root interface{}

	// Parent is the value that directly contains the leaf being validated.
	// For a struct field leaf it is the struct value declaring the field; for
	// an indexed or mapped leaf it is the owning slice/array/map value.
	Parent interface{}

	// Path is the location path from Root to the leaf. Struct field names use
	// the existing ErrorTag rule (the "json" tag by default); slice and array
	// indexes are int values and map keys are string values. The slice is
	// freshly allocated for every leaf; mutating it never changes the error
	// path or the location of another leaf.
	Path []interface{}
}

type fieldLocationContextKey struct{}

// LocationFromContext returns the FieldLocation attached to ctx while a
// FieldPath leaf is validated. It returns false when ctx carries no location,
// for example when the rule runs through the pointer-based Field() entry.
//
// The returned FieldLocation shares its Path slice with the context; the slice
// belongs to the current leaf and is not shared with any other leaf or with
// the generated error tree.
func LocationFromContext(ctx context.Context) (FieldLocation, bool) {
	if ctx == nil {
		return FieldLocation{}, false
	}
	loc, ok := ctx.Value(fieldLocationContextKey{}).(FieldLocation)
	return loc, ok
}

// contextWithFieldLocation returns a context that carries loc in addition to
// all values, deadline and cancellation of parent. A nil parent is treated as
// context.Background so that FieldPath rules also get a location when
// ValidateStruct (which passes no context) is used.
func contextWithFieldLocation(parent context.Context, loc FieldLocation) context.Context {
	if parent == nil {
		parent = context.Background()
	}
	return context.WithValue(parent, fieldLocationContextKey{}, loc)
}

// FieldPath binds rules to the concrete leaves selected by selector instead of
// a pointer to one field of one instance. It returns a *FieldRules that is
// passed to ValidateStruct or ValidateStructWithContext together with the
// ordinary Field() entries. The same configuration may validate different
// root instances, sequentially or concurrently; no per-request reflect value
// or object pointer is cached.
//
// Selector uses Go field names (never json aliases). A selector is a sequence of
// dot-separated field segments; each segment is a Go identifier optionally
// followed by brackets:
//
//   - Rows[*].Email selects the Email field of every element of Rows;
//   - Rows[0].Email selects the Email field of the first row;
//   - ByCode["a.b"].Limit selects Limit of the map value stored under the
//     JSON double-quoted key "a.b" (the dot is part of the key);
//   - Items[*][0] expands every element of Items and then the first element of
//     each nested slice/array.
//
// Brackets hold a non-negative decimal index for slices/arrays, a JSON
// double-quoted string key for string-keyed maps, or "*" to expand every
// element. Structs and struct pointers, slices/arrays and string-keyed maps
// may be mixed. Anonymous embedded fields must be named explicitly (for
// example Embedded.Field); the selector never promotes a same-named field from
// an embedded layer automatically.
//
// Wildcards expand in slice index order or in UTF-8 byte order of map keys.
// A nil intermediate pointer and an empty wildcard produce no leaves and
// never allocate objects. An explicit out-of-range index, a missing explicit
// map key, a missing or unexported field, a type mismatch or a syntax error
// is reported as an InternalError.
//
// When a validation batch contains any FieldPath, every Field/FieldPath target
// of the whole batch is resolved before any user rule runs: a later broken
// selector prevents earlier rules from executing. Two selectors resolving to
// the same concrete leaf (including wildcard/explicit overlap) are a
// configuration conflict reported as an InternalError. Multiple rules may be
// attached to a single FieldPath; they keep the usual rule short-circuit,
// Skip, Validatable and WithContext semantics once execution starts.
func FieldPath(selector string, rules ...Rule) *FieldRules {
	return &FieldRules{
		rules:    rules,
		selector: parseFieldSelector(selector),
	}
}

// fieldSelector is the parsed, request-independent form of a FieldPath
// selector. It is immutable and safe to share between concurrent validations.
type fieldSelector struct {
	raw      string
	ops      []selectorOp
	parseErr error
}

type selectorOpKind int

const (
	selectorFieldOp selectorOpKind = iota
	selectorBracketOp
)

// selectorOp is one traversal edge: a Go struct field or a bracket descent.
type selectorOp struct {
	kind    selectorOpKind
	name    string
	bracket bracketSpec
}

type bracketKind int

const (
	bracketIndex bracketKind = iota
	bracketKey
	bracketWildcard
)

// bracketSpec describes one [...] descent.
type bracketSpec struct {
	kind  bracketKind
	index uint64
	key   string
}

func (b bracketSpec) describe() string {
	switch b.kind {
	case bracketWildcard:
		return "[*]"
	case bracketKey:
		return "[" + strconv.Quote(b.key) + "]"
	default:
		return "[" + strconv.FormatUint(b.index, 10) + "]"
	}
}

// selectorParser is a small strict parser for the FieldPath selector grammar.
type selectorParser struct {
	src string
	pos int
}

func parseFieldSelector(selector string) *fieldSelector {
	p := &selectorParser{src: selector}
	ops, err := p.parse()
	return &fieldSelector{raw: selector, ops: ops, parseErr: err}
}

func (p *selectorParser) parse() ([]selectorOp, error) {
	if p.src == "" {
		return nil, fmt.Errorf("field path selector must not be empty")
	}
	var ops []selectorOp
	for {
		name, err := p.readIdentifier()
		if err != nil {
			return nil, err
		}
		ops = append(ops, selectorOp{kind: selectorFieldOp, name: name})

		for p.pos < len(p.src) && p.src[p.pos] == '[' {
			bracket, err := p.readBracket()
			if err != nil {
				return nil, err
			}
			ops = append(ops, selectorOp{kind: selectorBracketOp, bracket: bracket})
		}

		if p.pos == len(p.src) {
			return ops, nil
		}
		if p.src[p.pos] != '.' {
			return nil, p.syntaxError("expected '.' or '[' at byte %d", p.pos)
		}
		p.pos++ // consume the dot
		if p.pos >= len(p.src) {
			return nil, p.syntaxError("missing field name after '.'")
		}
	}
}

func (p *selectorParser) readIdentifier() (string, error) {
	start := p.pos
	r, size := utf8.DecodeRuneInString(p.src[p.pos:])
	if r == utf8.RuneError && size == 1 {
		return "", p.syntaxError("invalid UTF-8 in field name")
	}
	if !isIdentifierStart(r) {
		return "", p.syntaxError("expected a Go field name")
	}
	p.pos += size
	for p.pos < len(p.src) {
		r, size := utf8.DecodeRuneInString(p.src[p.pos:])
		if r == utf8.RuneError && size == 1 {
			return "", p.syntaxError("invalid UTF-8 in field name")
		}
		if !isIdentifierPart(r) {
			break
		}
		p.pos += size
	}
	return p.src[start:p.pos], nil
}

func isIdentifierStart(r rune) bool {
	return r == '_' || unicode.IsLetter(r)
}

func isIdentifierPart(r rune) bool {
	return r == '_' || unicode.IsLetter(r) || unicode.IsDigit(r)
}

func (p *selectorParser) readBracket() (bracketSpec, error) {
	open := p.pos
	p.pos++ // consume '['
	if p.pos >= len(p.src) {
		return bracketSpec{}, p.syntaxErrorAt(open, "missing ']'")
	}

	switch {
	case p.src[p.pos] == '*':
		p.pos++
		if err := p.expectBracketClose(); err != nil {
			return bracketSpec{}, err
		}
		return bracketSpec{kind: bracketWildcard}, nil

	case p.src[p.pos] == '"':
		key, next, err := p.readQuotedKey()
		if err != nil {
			return bracketSpec{}, err
		}
		p.pos = next
		if err := p.expectBracketClose(); err != nil {
			return bracketSpec{}, err
		}
		return bracketSpec{kind: bracketKey, key: key}, nil

	case p.src[p.pos] >= '0' && p.src[p.pos] <= '9':
		start := p.pos
		for p.pos < len(p.src) && p.src[p.pos] >= '0' && p.src[p.pos] <= '9' {
			p.pos++
		}
		digits := p.src[start:p.pos]
		index, err := strconv.ParseUint(digits, 10, 64)
		if err != nil {
			return bracketSpec{}, p.syntaxError("decimal index %q is out of range", digits)
		}
		if err := p.expectBracketClose(); err != nil {
			return bracketSpec{}, err
		}
		return bracketSpec{kind: bracketIndex, index: index}, nil

	default:
		return bracketSpec{}, p.syntaxError("bracket content must be a non-negative decimal index, a JSON double-quoted string key or '*'")
	}
}

// readQuotedKey scans a JSON double-quoted string starting at the current quote
// and returns the decoded key together with the byte position just after the
// closing quote.
func (p *selectorParser) readQuotedKey() (string, int, error) {
	start := p.pos
	i := p.pos + 1
	for i < len(p.src) {
		switch p.src[i] {
		case '\\':
			i += 2 // skip the escaped byte; json.Unmarshal validates the escape
			continue
		case '"':
			literal := p.src[start : i+1]
			var key string
			if err := json.Unmarshal([]byte(literal), &key); err != nil {
				return "", 0, p.syntaxError("invalid JSON string key: %v", err)
			}
			return key, i + 1, nil
		case '\n', '\r':
			return "", 0, p.syntaxError("JSON string key must not contain a raw newline")
		}
		i++
	}
	return "", 0, p.syntaxErrorAt(start, "unterminated JSON string key")
}

func (p *selectorParser) expectBracketClose() error {
	if p.pos >= len(p.src) || p.src[p.pos] != ']' {
		return p.syntaxError("expected ']'")
	}
	p.pos++
	return nil
}

func (p *selectorParser) syntaxError(format string, args ...interface{}) error {
	return p.syntaxErrorAt(p.pos, format, args...)
}

func (p *selectorParser) syntaxErrorAt(pos int, format string, args ...interface{}) error {
	return fmt.Errorf("invalid field path selector %q at byte %d: %s", p.src, pos, fmt.Sprintf(format, args...))
}

// canonStep is one edge of the request-local concrete identity of a leaf,
// expressed with Go field names and bracket coordinates. It is used only for
// conflict detection within one validation call.
type canonStep struct {
	tag byte // 'f' struct field, 'i' slice/array index, 'm' map key
	val string
}

// fpBranch is one expansion state while walking a selector.
type fpBranch struct {
	// v is the current value; it may be non-addressable (map values).
	v reflect.Value
	// parent is the container value that directly contains v.
	parent reflect.Value
	// ekeys are the string keys for the nested validation.Errors tree.
	ekeys []string
	// lpath are the typed FieldLocation.Path entries.
	lpath []interface{}
	// csteps are the Go-data-path identity steps for conflict detection.
	csteps []canonStep
}

// fieldPathTarget is one resolved concrete leaf of a FieldPath.
type fieldPathTarget struct {
	value   reflect.Value
	parent  reflect.Value
	path    []interface{}
	errKeys []string
	id      string
}

// fpUnit is one resolved entry of a ValidateStruct batch.
type fpUnit struct {
	fr      *FieldRules
	legacy  bool
	ft      *reflect.StructField
	fv      reflect.Value
	targets []fieldPathTarget
}

func hasFieldPath(fields []*FieldRules) bool {
	for _, fr := range fields {
		if fr != nil && fr.selector != nil {
			return true
		}
	}
	return false
}

// validateFieldPaths executes a batch that contains at least one FieldPath.
// Phase one resolves every entry (legacy Field pointers and selector
// expansions) and detects leaf conflicts; only after that do user rules run.
func validateFieldPaths(ctx context.Context, rootPtr interface{}, root reflect.Value, fields []*FieldRules) error {
	errs := Errors{}
	seenLeaves := make(map[string]struct{})
	units := make([]fpUnit, 0, len(fields))

	for i, fr := range fields {
		if fr.selector == nil {
			// Pointer-based Field entry in a mixed batch: resolve it up front
			// with the same checks and error indexes as the legacy flow.
			fv := reflect.ValueOf(fr.fieldPtr)
			if fv.Kind() != reflect.Ptr {
				return NewInternalError(ErrFieldPointer(i))
			}
			ft := findStructFieldCached(root, fv)
			if ft == nil {
				ft = findStructField(root, fv)
			}
			if ft == nil {
				return NewInternalError(ErrFieldNotFound(i))
			}
			units = append(units, fpUnit{fr: fr, legacy: true, ft: ft, fv: fv})
			continue
		}

		sel := fr.selector
		if sel.parseErr != nil {
			return NewInternalError(sel.parseErr)
		}
		targets, err := expandFieldSelector(root, sel)
		if err != nil {
			return NewInternalError(err)
		}
		for _, target := range targets {
			if _, duplicated := seenLeaves[target.id]; duplicated {
				return NewInternalError(fmt.Errorf(
					"field path selector %q resolves to a leaf already targeted by another field path", sel.raw))
			}
			seenLeaves[target.id] = struct{}{}
		}
		units = append(units, fpUnit{fr: fr, targets: targets})
	}

	for _, unit := range units {
		if unit.legacy {
			var err error
			if ctx == nil {
				err = Validate(unit.fv.Elem().Interface(), unit.fr.rules...)
			} else {
				err = ValidateWithContext(ctx, unit.fv.Elem().Interface(), unit.fr.rules...)
			}
			if abort := recordLegacyFieldError(errs, unit.ft, err); abort != nil {
				return abort
			}
			continue
		}

		for _, target := range unit.targets {
			loc := FieldLocation{
				Root:   rootPtr,
				Parent: target.parent.Interface(),
				Path:   target.path,
			}
			locCtx := contextWithFieldLocation(ctx, loc)
			// Always go through the context-aware entry so WithContext rules
			// receive the leaf location even when ValidateStruct (nil ctx)
			// is the outer entry point. Rule dispatch otherwise matches
			// Validate/ValidateStruct exactly.
			err := ValidateWithContext(locCtx, target.value.Interface(), unit.fr.rules...)
			if err != nil {
				if ie, ok := err.(InternalError); ok && ie.InternalError() != nil {
					return err
				}
				putPathError(errs, target.errKeys, err)
			}
		}
	}

	if len(errs) > 0 {
		return errs
	}
	return nil
}

// recordLegacyFieldError merges an error of a pointer-based Field entry into
// errs using the historical field-name and anonymous-embedding rules. It
// returns the InternalError that must abort the whole validation, or nil when
// the error was recorded in errs.
func recordLegacyFieldError(errs Errors, ft *reflect.StructField, err error) error {
	if err == nil {
		return nil
	}
	if ie, ok := err.(InternalError); ok && ie.InternalError() != nil {
		return err
	}
	if ft.Anonymous {
		// merge errors from anonymous struct field
		if es, ok := err.(Errors); ok {
			for name, value := range es {
				errs[name] = value
			}
			return nil
		}
	}
	errs[getErrorFieldName(ft)] = err
	return nil
}

// expandFieldSelector walks sel against root and returns every concrete leaf
// in deterministic expansion order.
func expandFieldSelector(root reflect.Value, sel *fieldSelector) ([]fieldPathTarget, error) {
	branches := []fpBranch{{v: root}}
	for _, op := range sel.ops {
		expanded := make([]fpBranch, 0, len(branches))
		for _, branch := range branches {
			next, err := branch.apply(op)
			if err != nil {
				return nil, err
			}
			expanded = append(expanded, next...)
		}
		branches = expanded
	}

	targets := make([]fieldPathTarget, 0, len(branches))
	for _, branch := range branches {
		targets = append(targets, fieldPathTarget{
			value:   branch.v,
			parent:  branch.parent,
			path:    branch.lpath,
			errKeys: branch.ekeys,
			id:      canonID(branch.csteps),
		})
	}
	return targets, nil
}

func (b fpBranch) apply(op selectorOp) ([]fpBranch, error) {
	switch op.kind {
	case selectorFieldOp:
		return b.field(op.name)
	case selectorBracketOp:
		return b.bracket(op.bracket)
	default:
		return nil, fmt.Errorf("unknown field path selector operation %d", op.kind)
	}
}

// derefContainer unwraps non-nil pointers and interfaces to reach the concrete
// container. The boolean is false when a nil pointer/interface is encountered:
// the traversed branch then yields no leaf.
func derefContainer(v reflect.Value) (reflect.Value, bool) {
	for v.Kind() == reflect.Ptr || v.Kind() == reflect.Interface {
		if v.IsNil() {
			return reflect.Value{}, false
		}
		v = v.Elem()
	}
	return v, true
}

// field descends through a directly declared (non-promoted) exported struct
// field named name.
func (b fpBranch) field(name string) ([]fpBranch, error) {
	cur, alive := derefContainer(b.v)
	if !alive {
		return []fpBranch{}, nil
	}
	if cur.Kind() != reflect.Struct {
		return nil, fmt.Errorf("field %q cannot be selected from a %s value", name, cur.Kind())
	}
	sf, index := directStructField(cur.Type(), name)
	if sf == nil {
		return nil, fmt.Errorf("field %q not found in %s", name, cur.Type())
	}
	if sf.PkgPath != "" {
		return nil, fmt.Errorf("field %q of %s is unexported and cannot be selected", name, cur.Type())
	}

	child := cur.Field(index)
	errorKey := getErrorFieldName(sf)
	return []fpBranch{{
		v:      child,
		parent: cur,
		ekeys:  appendString(b.ekeys, errorKey),
		lpath:  appendInterface(b.lpath, errorKey),
		csteps: appendCanon(b.csteps, canonStep{tag: 'f', val: name}),
	}}, nil
}

// directStructField returns the field with the given Go name declared directly
// by t (no promotion through anonymous embedded fields).
func directStructField(t reflect.Type, name string) (*reflect.StructField, int) {
	for i := 0; i < t.NumField(); i++ {
		sf := t.Field(i)
		if sf.Name == name {
			return &sf, i
		}
	}
	return nil, -1
}

// bracket descends through a slice/array index or a string-keyed map.
func (b fpBranch) bracket(spec bracketSpec) ([]fpBranch, error) {
	cur, alive := derefContainer(b.v)
	if !alive {
		// A nil intermediate pointer/interface cannot be indexed or keyed;
		// the branch produces no leaf and no object is created.
		return []fpBranch{}, nil
	}
	switch cur.Kind() {
	case reflect.Slice, reflect.Array:
		return b.sliceBracket(cur, spec)
	case reflect.Map:
		return b.mapBracket(cur, spec)
	default:
		return nil, fmt.Errorf("bracket %s cannot be applied to a %s value", spec.describe(), cur.Kind())
	}
}

func (b fpBranch) sliceBracket(cur reflect.Value, spec bracketSpec) ([]fpBranch, error) {
	length := cur.Len()
	if spec.kind == bracketWildcard {
		branches := make([]fpBranch, 0, length)
		for i := 0; i < length; i++ {
			indexKey := strconv.Itoa(i)
			branches = append(branches, b.childBranch(
				cur.Index(i), cur, indexKey, i,
				canonStep{tag: 'i', val: indexKey},
			))
		}
		return branches, nil
	}

	if spec.index >= uint64(length) {
		return nil, fmt.Errorf("index %d is out of range for %s with length %d", spec.index, cur.Kind(), length)
	}
	i := int(spec.index)
	indexKey := strconv.Itoa(i)
	return []fpBranch{b.childBranch(
		cur.Index(i), cur, indexKey, i,
		canonStep{tag: 'i', val: indexKey},
	)}, nil
}

func (b fpBranch) mapBracket(cur reflect.Value, spec bracketSpec) ([]fpBranch, error) {
	keyType := cur.Type().Key()
	if keyType.Kind() != reflect.String {
		return nil, fmt.Errorf("map key type %s is not a string kind", keyType)
	}

	if spec.kind == bracketWildcard {
		keys := cur.MapKeys()
		// UTF-8 byte order: sort.Strings compares bytes, and UTF-8 preserves
		// code point order.
		sort.Slice(keys, func(i, j int) bool {
			return keys[i].String() < keys[j].String()
		})
		branches := make([]fpBranch, 0, len(keys))
		for _, keyValue := range keys {
			key := keyValue.String()
			branches = append(branches, b.childBranch(
				cur.MapIndex(keyValue), cur, key, key,
				canonStep{tag: 'm', val: key},
			))
		}
		return branches, nil
	}

	keyValue := reflect.ValueOf(spec.key)
	if keyValue.Type() != keyType {
		// A named string key type is convertible from a plain string.
		keyValue = keyValue.Convert(keyType)
	}
	child := cur.MapIndex(keyValue)
	if !child.IsValid() {
		return nil, fmt.Errorf("map key %q does not exist in %s", spec.key, cur.Type())
	}
	return []fpBranch{b.childBranch(
		child, cur, spec.key, spec.key,
		canonStep{tag: 'm', val: spec.key},
	)}, nil
}

// childBranch derives a branch for the value reached through one bracket edge.
func (b fpBranch) childBranch(child, parent reflect.Value, errorKey string, locationValue interface{}, step canonStep) fpBranch {
	return fpBranch{
		v:      child,
		parent: parent,
		ekeys:  appendString(b.ekeys, errorKey),
		lpath:  appendInterface(b.lpath, locationValue),
		csteps: appendCanon(b.csteps, step),
	}
}

func appendString(base []string, extra string) []string {
	out := make([]string, 0, len(base)+1)
	out = append(out, base...)
	return append(out, extra)
}

func appendInterface(base []interface{}, extra interface{}) []interface{} {
	out := make([]interface{}, 0, len(base)+1)
	out = append(out, base...)
	return append(out, extra)
}

func appendCanon(base []canonStep, extra canonStep) []canonStep {
	out := make([]canonStep, 0, len(base)+1)
	out = append(out, base...)
	return append(out, extra)
}

// canonID encodes the Go-data path with length-prefixed segments so that
// coordinates containing arbitrary characters (map keys may contain '/',
// dots or digits) cannot make two different paths collide.
func canonID(steps []canonStep) string {
	var builder strings.Builder
	for _, step := range steps {
		builder.WriteByte(step.tag)
		builder.WriteString(strconv.Itoa(len(step.val)))
		builder.WriteByte(':')
		builder.WriteString(step.val)
	}
	return builder.String()
}

// putPathError places err into the nested Errors tree described by keys.
// Every key is a single map key: a dot inside a map key is never split.
func putPathError(errs Errors, keys []string, err error) {
	current := errs
	for i, key := range keys {
		if i == len(keys)-1 {
			current[key] = err
			return
		}
		next, ok := current[key].(Errors)
		if !ok {
			next = Errors{}
			current[key] = next
		}
		current = next
	}
}
