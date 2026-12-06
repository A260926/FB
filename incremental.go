package validator

import (
	"context"
	"fmt"
	"reflect"
	"strconv"
	"strings"
)

// nsSegment is one parsed piece of a dotted/bracketed field namespace.
// Index segments represent slice/array positions ([2]) as well as map keys
// ([key]); the numeric flag distinguishes slice positions from map keys.
type nsSegment struct {
	name  string
	index bool
	// numeric reports whether an index segment holds a slice/array position.
	numeric bool
	pos     int
}

// InvalidFieldPathError describes a change path passed to StructIncremental
// that cannot be resolved against the validated struct.
type InvalidFieldPathError struct {
	// Path is the offending path as provided by the caller.
	Path string
	// Reason explains why the path could not be resolved.
	Reason string
}

// Error implements the error interface.
func (e *InvalidFieldPathError) Error() string {
	return fmt.Sprintf("validator: invalid field path %q: %s", e.Path, e.Reason)
}

// incrementalRun carries the per-call state of an incremental validation. It
// is reachable from the pooled validate struct through the inc field and never
// escapes the call.
//
// A precompute walk over the actual value resolves every changed path to the
// cached cStruct/cField it lands on and records the affected fields, forced
// subtrees and dive elements. The executor then performs plain map lookups, so
// the hot validation path stays allocation-light while all dependency
// propagation (including nested and cross level references) is decided up
// front.
type incrementalRun struct {
	// v is the owning validator, used to read and lazily compile struct
	// caches during the precompute walk.
	v *Validate
	// vd is the pooled per-call validate, borrowed for its type extraction
	// logic so the walk mirrors the executor (custom types, Valuer, pointers).
	vd *validate
	// rootPrefix is the namespace of the root struct plus a trailing dot,
	// e.g. "Order."; it is empty for anonymous root structs.
	rootPrefix string
	// changed holds the parsed caller provided change paths, relative to the
	// root struct.
	changed [][]nsSegment
	// selectedFields maps a struct namespace (no trailing dot, Go field
	// names) to the names of fields that must run within that struct.
	selectedFields map[string]map[string]struct{}
	// forcedStructs holds struct namespaces whose whole subtree must run.
	forcedStructs map[string]struct{}
	// selectedElements holds the namespaces of dive elements (slice and map)
	// that must run.
	selectedElements map[string]struct{}
	// affected accumulates every namespace selected so far, starting with the
	// caller change paths and growing with each selected field. It drives the
	// global fixpoint that propagates dependencies across nested structs.
	affected     [][]nsSegment
	affectedKeys map[string]struct{}
}

// StructIncremental validates only the fields affected by the provided change
// paths instead of the whole struct.
//
// paths use the same dotted and bracketed namespace convention as
// StructPartial, expressed with the struct's Go field names, e.g. "Start",
// "Inner.Code" or "Lines[1].Amount". A path always covers its whole subtree:
// passing "Inner" re-validates Inner and everything reachable through it, and
// passing "Lines" re-validates every slice element.
//
// Besides the changed fields themselves, StructIncremental re-runs every field
// whose compiled tag dependencies overlap the change set: a field tagged
// gtefield=Start is re-checked when Start changes, including across nested
// structs and dive'd slice elements. Deleting Lines[1] shifts the remaining
// elements, so every element at or after the reported index is re-validated.
// Struct level callbacks without registered dependencies run conservatively
// when their struct subtree changes.
//
// The returned errors are produced by the same execution path as Struct, so
// Namespace, StructNamespace, alias tags and translations are identical to a
// full validation restricted to the affected fields.
//
// It returns InvalidValidationError for bad values and InvalidFieldPathError
// for paths that do not resolve against the struct.
func (v *Validate) StructIncremental(s interface{}, paths ...string) error {
	return v.StructIncrementalCtx(context.Background(), s, paths...)
}

// StructIncrementalCtx is the context.Context aware variant of StructIncremental.
func (v *Validate) StructIncrementalCtx(ctx context.Context, s interface{}, paths ...string) (err error) {
	if len(paths) == 0 {
		return &InvalidFieldPathError{Reason: "at least one change path is required"}
	}

	val := reflect.ValueOf(s)
	top := val

	if val.Kind() == reflect.Ptr && !val.IsNil() {
		val = val.Elem()
	}

	if val.Kind() != reflect.Struct || val.Type().ConvertibleTo(timeType) {
		return &InvalidValidationError{Type: reflect.TypeOf(s)}
	}

	run := &incrementalRun{
		v:                v,
		selectedFields:   make(map[string]map[string]struct{}),
		forcedStructs:    make(map[string]struct{}),
		selectedElements: make(map[string]struct{}),
	}
	if name := val.Type().Name(); len(name) > 0 {
		run.rootPrefix = name + "."
	}

	run.changed = make([][]nsSegment, 0, len(paths))
	run.affected = make([][]nsSegment, 0, len(paths))
	run.affectedKeys = make(map[string]struct{})
	for _, path := range paths {
		segments, perr := parseAndVerifyPath(val, path)
		if perr != nil {
			return perr
		}
		run.changed = append(run.changed, segments)
		run.addAffected(segments)
	}

	// Ensure the root (and transitively every nested type reached during the
	// walk) is compiled so the cached dependency information is available.
	if _, ok := v.structCache.Get(val.Type()); !ok {
		v.extractStructCache(val, val.Type().Name())
	}

	// Borrow the pooled per-call validate up front so the selection walk can
	// reuse the exact pointer/custom-type/Valuer extraction the executor will
	// apply during the real run.
	vd := v.pool.Get().(*validate)
	run.vd = vd
	run.precompute(val)

	vd.top = top
	vd.isPartial = false
	vd.inc = run

	vd.validateStruct(ctx, top, val, val.Type(), vd.ns[0:0], vd.actualNs[0:0], nil)

	if len(vd.errs) > 0 {
		err = vd.errs
		vd.errs = nil
	}

	vd.inc = nil
	v.pool.Put(vd)

	return
}

// precompute walks the struct value until the affected set reaches a fixpoint.
// Each pass seeds selection from every currently affected namespace; newly
// selected fields enlarge the set, which may unlock dependents in other nested
// structs on the next pass. The set only grows, so cyclic dependencies
// converge and each affected field runs at most once.
func (r *incrementalRun) precompute(root reflect.Value) {
	for {
		before := len(r.affected)
		r.walkStruct(root, nil, false)
		if len(r.affected) == before {
			return
		}
	}
}

// addAffected records one namespace as affected, deduplicating by key.
func (r *incrementalRun) addAffected(rel []nsSegment) {
	key := segmentsKey(rel)
	if _, ok := r.affectedKeys[key]; ok {
		return
	}
	r.affectedKeys[key] = struct{}{}
	cp := make([]nsSegment, len(rel))
	copy(cp, rel)
	r.affected = append(r.affected, cp)
}

// overlapsAffected reports whether pattern intersects any affected namespace.
func (r *incrementalRun) overlapsAffected(pattern []nsSegment) bool {
	for _, affected := range r.affected {
		if pathsOverlap(affected, pattern) {
			return true
		}
	}
	return false
}

// depsOverlapAffected reports whether any compiled dependency relative to
// structRel intersects an affected namespace.
func (r *incrementalRun) depsOverlapAffected(rel []nsSegment, deps []string) bool {
	for _, dep := range deps {
		if r.overlapsAffected(joinPath(rel, dep)) {
			return true
		}
	}
	return false
}

// walkStruct resolves the affected fields of one struct value.
func (r *incrementalRun) walkStruct(current reflect.Value, rel []nsSegment, forced bool) {
	var kind reflect.Kind
	current, kind, _ = r.vd.extractTypeInternal(current, false)

	if kind != reflect.Struct || current.Type().ConvertibleTo(timeType) {
		return
	}

	structKey := segmentsKey(rel)
	if forced {
		r.forcedStructs[structKey] = struct{}{}
	}

	cached, ok := r.v.structCache.Get(current.Type())
	if !ok {
		cached = r.v.extractStructCache(current, current.Type().Name())
	}

	// Resolve the seed fields: fields covered by an affected namespace
	// themselves and fields whose compiled tag dependencies overlap one.
	selectedNames := make(map[string]struct{})
	for _, f := range cached.fields {
		fieldRel := appendPath(rel, f.name)
		if forced || r.overlapsAffected(fieldRel) || r.depsOverlapAffected(rel, f.deps) || r.depsOverlapAffected(rel, f.elemDeps) {
			selectedNames[f.name] = struct{}{}
		}
	}

	// Expand the seeds through the compiled dependents graph to a fixpoint so
	// chained constraints within this struct (A depends on B, B depends on C)
	// are all re-checked. The set only ever grows, so cyclic dependencies
	// converge and run once.
	for {
		grew := false
		for name := range selectedNames {
			for _, idx := range cached.dependents[name] {
				dependent := cached.fields[idx]
				if _, ok := selectedNames[dependent.name]; ok {
					continue
				}
				selectedNames[dependent.name] = struct{}{}
				grew = true
			}
		}
		if !grew {
			break
		}
	}

	for _, f := range cached.fields {
		if _, ok := selectedNames[f.name]; !ok {
			continue
		}

		fv := current.Field(f.idx)
		fieldRel := appendPath(rel, f.name)

		if _, exists := r.selectedFields[structKey][f.name]; !exists {
			r.addSelectedField(structKey, f.name)
			r.addAffected(fieldRel)
		}

		// A change path covering the field itself (or an ancestor) means the
		// whole field subtree must run; a change merely located deeper inside,
		// or a pure dependency hit, keeps selection precise within the nested
		// structs below.
		subtreeForced := forced || r.coversChange(fieldRel)
		r.walkField(fv, f, f.cTags, rel, fieldRel, subtreeForced)
	}
}

// walkField continues the precompute walk through a selected field. ct is the
// remaining portion of the cached tag chain, which advances past each dive.
func (r *incrementalRun) walkField(fv reflect.Value, f *cField, ct *cTag, structRel, fieldRel []nsSegment, forced bool) {
	value, kind, _ := r.vd.extractTypeInternal(fv, false)

	switch kind {
	case reflect.Struct:
		if value.Type().ConvertibleTo(timeType) {
			return
		}
		if fieldChainSkipsStruct(ct) {
			return
		}
		r.walkStruct(value, fieldRel, forced)

	case reflect.Slice, reflect.Array:
		if !chainHasDive(ct) {
			return
		}
		inner := chainAfterDive(ct)
		for i := 0; i < value.Len(); i++ {
			elemRel := appendIndex(fieldRel, strconv.Itoa(i), true, i)
			if !r.elementSelected(structRel, fieldRel, elemRel, f, true) {
				continue
			}
			r.selectedElements[segmentsKey(elemRel)] = struct{}{}
			// A shifted element carries different content under the same
			// namespace, so the whole element subtree is re-validated.
			elemForced := forced || r.coversChange(elemRel) || r.shiftedByChange(fieldRel, elemRel)
			// structRel is deliberately preserved across dives: the compiled
			// dependencies of f are relative to the struct owning the field.
			r.walkField(value.Index(i), f, inner, structRel, elemRel, elemForced)
		}

	case reflect.Map:
		if !chainHasDive(ct) {
			return
		}
		inner := chainAfterDive(ct)
		for _, key := range value.MapKeys() {
			elemRel := appendIndex(fieldRel, fmt.Sprintf("%v", key.Interface()), false, 0)
			if !r.elementSelected(structRel, fieldRel, elemRel, f, false) {
				continue
			}
			r.selectedElements[segmentsKey(elemRel)] = struct{}{}
			elemForced := forced || r.coversChange(elemRel)
			r.walkField(value.MapIndex(key), f, inner, structRel, elemRel, elemForced)
		}
	}
}

// shiftedByChange reports whether any change path edits the slice owning
// elemRel at an index no greater than the element's own index.
func (r *incrementalRun) shiftedByChange(fieldRel, elemRel []nsSegment) bool {
	for _, changed := range r.changed {
		if shiftOverlap(changed, fieldRel, elemRel) {
			return true
		}
	}
	return false
}

// elementSelected decides whether one dive element runs. Slice edits shift
// every element at or after the changed index; post-dive tag dependencies
// resolved on the containing struct force every element, while references
// inside the collection are instantiated per element index.
func (r *incrementalRun) elementSelected(structRel, fieldRel, elemRel []nsSegment, f *cField, numeric bool) bool {
	// Direct change coverage is decided against the caller change paths only:
	// the global affected set would contain the collection field itself and
	// therefore force every element.
	for _, changed := range r.changed {
		if pathsOverlap(changed, elemRel) {
			return true
		}
		if numeric && shiftOverlap(changed, fieldRel, elemRel) {
			return true
		}
	}

	// Post-dive tags resolve on the containing struct rather than on the
	// element, so a change to one of their references re-runs every element.
	if r.depsOverlapAffected(structRel, f.elemDeps) {
		return true
	}

	// Pre-dive references located inside the collection subtree are
	// instantiated to this element's index before matching.
	fieldName := fieldRel[len(fieldRel)-1].name
	for _, dep := range f.deps {
		depPath := joinPath(structRel, dep)
		if !pathWithin(depPath, fieldRel) {
			continue
		}

		depSegs, err := parseNamespace(dep)
		if err != nil || len(depSegs) == 0 || depSegs[0].name != fieldName {
			continue
		}

		if len(depSegs) == 1 {
			if r.overlapsAffected(depPath) {
				return true
			}
			continue
		}

		pattern := make([]nsSegment, 0, len(elemRel)+len(depSegs)-1)
		pattern = append(pattern, elemRel...)
		pattern = append(pattern, depSegs[1:]...)
		if r.overlapsAffected(pattern) {
			return true
		}
	}

	return false
}

// addSelectedField records one selected field of a struct namespace.
func (r *incrementalRun) addSelectedField(structKey, field string) {
	set := r.selectedFields[structKey]
	if set == nil {
		set = make(map[string]struct{})
		r.selectedFields[structKey] = set
	}
	set[field] = struct{}{}
}

// overlapsChange reports whether pattern intersects any caller change path:
// either the change covers the pattern (the pattern or a descendant changed)
// or the pattern covers the change (an ancestor changed).
func (r *incrementalRun) overlapsChange(pattern []nsSegment) bool {
	for _, changed := range r.changed {
		if pathsOverlap(changed, pattern) {
			return true
		}
	}
	return false
}

// coversChange reports whether a change path covers the whole pattern subtree,
// i.e. the change is the pattern itself or one of its ancestors.
func (r *incrementalRun) coversChange(pattern []nsSegment) bool {
	for _, changed := range r.changed {
		if pathCovers(changed, pattern) {
			return true
		}
	}
	return false
}

// pathCovers reports whether outer contains inner as a subtree.
func pathCovers(outer, inner []nsSegment) bool {
	if len(outer) > len(inner) {
		return false
	}
	for i := range outer {
		o, n := outer[i], inner[i]
		if o.index != n.index || o.name != n.name {
			return false
		}
	}
	return true
}

// structLevelSelected reports whether a struct level callback reached at
// structRel must run. Without explicit dependencies any change within the
// struct subtree is enough; declared dependencies narrow this down.
func (r *incrementalRun) structLevelSelected(cs *cStruct, structRel []nsSegment) bool {
	if !cs.hasExplicitDeps {
		for _, changed := range r.changed {
			if pathsOverlap(changed, structRel) {
				return true
			}
		}
		return false
	}

	for _, dep := range cs.explicitDeps {
		if r.overlapsChange(joinPath(structRel, wildcardIndexes(dep))) {
			return true
		}
	}
	return false
}

// fieldSelected is consulted by the executor for a cField reached at the
// struct namespace structKey.
func (r *incrementalRun) fieldSelected(structKey string, f *cField) bool {
	if _, ok := r.forcedStructs[structKey]; ok {
		return true
	}
	set, ok := r.selectedFields[structKey]
	if !ok {
		return false
	}
	_, ok = set[f.name]
	return ok
}

// elementSelectedKey is consulted by the executor's dive loops.
func (r *incrementalRun) elementSelectedKey(key string) bool {
	_, ok := r.selectedElements[key]
	return ok
}

// diveElementKey builds the selectedElements key for a dive element, matching
// the namespace produced by the precompute walk: structKey, field name and an
// indexed bracket segment joined without trailing dots.
func diveElementKey(structKey, field, index string) string {
	var b strings.Builder
	b.Grow(len(structKey) + len(field) + len(index) + 4)
	if len(structKey) > 0 {
		b.WriteString(structKey)
		b.WriteString(namespaceSeparator)
	}
	b.WriteString(field)
	b.WriteString(leftBracket)
	b.WriteString(index)
	b.WriteString(rightBracket)
	return b.String()
}

// relativeNamespace strips the root struct prefix from an executor namespace.
// The namespaces passed around by the executor always use Go struct field
// names for the actual namespace, which is what change paths are expressed in.
func (r *incrementalRun) relativeNamespace(structNs []byte) []nsSegment {
	ns := string(structNs)
	if len(r.rootPrefix) > 0 && strings.HasPrefix(ns, r.rootPrefix) {
		ns = ns[len(r.rootPrefix):]
	}
	if len(ns) == 0 {
		return nil
	}
	segments, err := parseNamespace(ns)
	if err != nil {
		// Executor-produced namespaces are always well formed; keep the error
		// surface for caller paths only and treat an internal mismatch as no
		// match rather than interrupting the run.
		return nil
	}
	return segments
}

// pathsOverlap reports whether the subtrees of the two paths intersect. The
// pattern may carry [*] wildcards matching any slice/array index; the changed
// path carries concrete indexes.
func pathsOverlap(changed, pattern []nsSegment) bool {
	i := 0
	for ; i < len(changed) && i < len(pattern); i++ {
		c, p := changed[i], pattern[i]

		if p.index {
			if !c.index {
				return false
			}
			// [*] matches every index; a concrete pattern index must match.
			if p.name != wildcardIndexName && p.name != c.name {
				return false
			}
			continue
		}

		if c.index || c.name != p.name {
			return false
		}
	}

	// Reaching the end of either side means one path is a prefix of the other,
	// i.e. one subtree contains the other.
	return true
}

// shiftOverlap handles slice insert/delete semantics. A change landing exactly
// on an element of the collection identified by fieldRel (e.g. deleting
// "Rows[0][0]") shifts every element with an index at or after the reported
// one. A change deeper inside an element is an in-place edit and must not shift
// its siblings. The comparison is purely segment-wise so it works for nested
// dives where fieldRel itself ends in an index segment.
func shiftOverlap(changed, fieldRel, elemRel []nsSegment) bool {
	// Only a path ending at an element of this collection represents a
	// structural change.
	if len(changed) != len(fieldRel)+1 {
		return false
	}

	for i := range fieldRel {
		if changed[i] != fieldRel[i] {
			return false
		}
	}

	changedSeg := changed[len(fieldRel)]
	elemSeg := elemRel[len(fieldRel)]
	if !changedSeg.index || !elemSeg.index || !changedSeg.numeric || !elemSeg.numeric {
		return false
	}

	return elemSeg.pos >= changedSeg.pos
}

// pathWithin reports whether path is located inside the subtree of parent.
func pathWithin(path, parent []nsSegment) bool {
	if len(path) < len(parent) {
		return false
	}
	for i := range parent {
		if path[i].index != parent[i].index || path[i].name != parent[i].name {
			return false
		}
	}
	return true
}

func appendPath(prefix []nsSegment, field string) []nsSegment {
	out := make([]nsSegment, 0, len(prefix)+1)
	out = append(out, prefix...)
	return append(out, nsSegment{name: field})
}

// appendIndex returns prefix plus one slice/array/map index segment.
func appendIndex(prefix []nsSegment, key string, numeric bool, pos int) []nsSegment {
	out := make([]nsSegment, 0, len(prefix)+1)
	out = append(out, prefix...)
	return append(out, nsSegment{name: key, index: true, numeric: numeric, pos: pos})
}

// joinPath combines a struct-relative prefix with a compiled dependency that
// may contain dotted and wildcarded bracket segments.
func joinPath(prefix []nsSegment, dep string) []nsSegment {
	segments, err := parseNamespace(dep)
	if err != nil {
		return prefix
	}
	out := make([]nsSegment, 0, len(prefix)+len(segments))
	out = append(out, prefix...)
	return append(out, segments...)
}

func segmentsKey(rel []nsSegment) string {
	if len(rel) == 0 {
		return ""
	}

	var b strings.Builder
	for i, seg := range rel {
		if seg.index {
			b.WriteString(leftBracket)
			b.WriteString(seg.name)
			b.WriteString(rightBracket)
			continue
		}
		if i > 0 {
			b.WriteString(namespaceSeparator)
		}
		b.WriteString(seg.name)
	}
	return b.String()
}

// chainHasDive reports whether the cached tag chain enters a dive.
func chainHasDive(ct *cTag) bool {
	for ; ct != nil; ct = ct.next {
		if ct.typeof == typeDive {
			return true
		}
	}
	return false
}

// chainAfterDive returns the tag chain following the first dive tag.
func chainAfterDive(ct *cTag) *cTag {
	for ; ct != nil; ct = ct.next {
		if ct.typeof == typeDive {
			return ct.next
		}
	}
	return nil
}

// fieldChainSkipsStruct reports whether a nostructlevel tag prevents the
// executor from descending into the field's nested struct.
func fieldChainSkipsStruct(ct *cTag) bool {
	for ; ct != nil; ct = ct.next {
		if ct.typeof == typeNoStructLevel {
			return true
		}
	}
	return false
}

// parseAndVerifyPath splits a change path into segments and walks the struct
// types to reject unknown fields up front.
func parseAndVerifyPath(root reflect.Value, path string) ([]nsSegment, *InvalidFieldPathError) {
	if strings.HasPrefix(path, namespaceSeparator) || strings.HasSuffix(path, namespaceSeparator) || strings.Contains(path, namespaceSeparator+namespaceSeparator) {
		return nil, &InvalidFieldPathError{Path: path, Reason: "path must not contain empty field segments"}
	}

	segments, err := parseNamespace(path)
	if err != nil {
		return nil, &InvalidFieldPathError{Path: path, Reason: err.Error()}
	}

	typ := root.Type()

	for i, seg := range segments {
		if seg.index {
			switch typ.Kind() {
			case reflect.Slice, reflect.Array:
				if seg.numeric {
					if seg.pos < 0 {
						return nil, &InvalidFieldPathError{Path: path, Reason: "slice index must not be negative"}
					}
					if typ.Kind() == reflect.Array && seg.pos >= typ.Len() {
						return nil, &InvalidFieldPathError{Path: path, Reason: fmt.Sprintf("index %d is out of bounds", seg.pos)}
					}
				}
				typ = typ.Elem()
			case reflect.Map:
				// Map keys are runtime data and cannot be verified against
				// static struct information.
				typ = typ.Elem()
			default:
				return nil, &InvalidFieldPathError{Path: path, Reason: fmt.Sprintf("%q is not indexable", remainingName(segments, i))}
			}
			continue
		}

		// Dereference pointer layers until a struct is reached.
		for typ.Kind() == reflect.Ptr {
			typ = typ.Elem()
		}

		if typ.Kind() == reflect.Interface {
			return nil, &InvalidFieldPathError{Path: path, Reason: fmt.Sprintf("cannot descend into interface field %q", seg.name)}
		}

		if typ.Kind() != reflect.Struct {
			return nil, &InvalidFieldPathError{Path: path, Reason: fmt.Sprintf("field %q does not exist", seg.name)}
		}

		if typ.ConvertibleTo(timeType) {
			return nil, &InvalidFieldPathError{Path: path, Reason: fmt.Sprintf("field %q does not exist on time.Time", seg.name)}
		}

		fld, ok := directStructField(typ, seg.name)
		if !ok {
			return nil, &InvalidFieldPathError{Path: path, Reason: fmt.Sprintf("field %q does not exist on %s", seg.name, typ.Name())}
		}
		typ = fld.Type
	}

	return segments, nil
}

// directStructField finds a field declared directly on typ, ignoring fields
// promoted through embedded structs (those carry their embedding type's
// namespace segment during validation).
func directStructField(typ reflect.Type, name string) (reflect.StructField, bool) {
	for i := 0; i < typ.NumField(); i++ {
		fld := typ.Field(i)
		if fld.Name == name {
			return fld, true
		}
	}
	return reflect.StructField{}, false
}

func remainingName(segments []nsSegment, upTo int) string {
	var b strings.Builder
	for i := 0; i <= upTo && i < len(segments); i++ {
		if segments[i].index {
			b.WriteString(leftBracket)
			b.WriteString(segments[i].name)
			b.WriteString(rightBracket)
		} else {
			if b.Len() > 0 {
				b.WriteString(namespaceSeparator)
			}
			b.WriteString(segments[i].name)
		}
	}
	return b.String()
}

// parseNamespace splits "Lines[1].Amount" into field and index segments.
func parseNamespace(path string) ([]nsSegment, error) {
	if len(path) == 0 {
		return nil, fmt.Errorf("path must not be empty")
	}

	var segments []nsSegment

	for len(path) > 0 {
		if path[0] == '.' {
			path = path[1:]
			continue
		}

		idx := strings.IndexAny(path, namespaceSeparator+leftBracket)
		if idx == -1 {
			if err := checkFieldToken(path); err != nil {
				return nil, err
			}
			segments = append(segments, nsSegment{name: path})
			break
		}

		if path[idx] == '.' {
			token := path[:idx]
			if err := checkFieldToken(token); err != nil {
				return nil, err
			}
			segments = append(segments, nsSegment{name: token})
			path = path[idx+1:]
			continue
		}

		// left bracket
		if idx > 0 {
			if err := checkFieldToken(path[:idx]); err != nil {
				return nil, err
			}
			segments = append(segments, nsSegment{name: path[:idx]})
			path = path[idx:]
		}

		end := strings.IndexByte(path, rightBracket[0])
		if end < 0 {
			return nil, fmt.Errorf("missing closing %q", rightBracket)
		}

		inside := path[1:end]
		if len(inside) == 0 {
			return nil, fmt.Errorf("empty index in brackets")
		}

		seg := nsSegment{name: inside, index: true}
		if pos, err := strconv.Atoi(inside); err == nil {
			seg.numeric = true
			seg.pos = pos
		}
		segments = append(segments, seg)

		path = path[end+1:]
		if len(path) > 0 {
			switch path[0] {
			case namespaceSeparator[0]:
				path = path[1:]
			case leftBracket[0]:
				// Nested dive namespaces such as Rows[0][1]; the next loop
				// iteration consumes the following index segment.
			default:
				return nil, fmt.Errorf("expected %q or %q after %q", namespaceSeparator, leftBracket, rightBracket)
			}
		}
	}

	return segments, nil
}

func checkFieldToken(token string) error {
	if len(token) == 0 {
		return fmt.Errorf("empty field name in path")
	}
	if strings.ContainsAny(token, leftBracket+rightBracket) {
		return fmt.Errorf("malformed index in path")
	}
	return nil
}
