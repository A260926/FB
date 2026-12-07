// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: © 2015 LabStack LLC and Echo contributors

package echo

import (
	"encoding"
	"encoding/xml"
	"errors"
	"fmt"
	"go/ast"
	"mime/multipart"
	"net/http"
	"reflect"
	"sort"
	"strings"
	"sync"
)

// maxNestedIndex is the largest array index accepted by nested addressing.
const maxNestedIndex = 255

// NestedFieldError describes a single query/form input key that could not be bound by
// NestedBinder.
type NestedFieldError struct {
	// Source is "query" or "form".
	Source string
	// Key is the original, unmodified input key, e.g. "recipients[02].quantity".
	Key string
	// FieldPath is the resolved Go path, e.g. "Recipients[2].Quantity". An unknown tail
	// segment keeps the nearest resolved Go prefix; it is empty when nothing at the root
	// could be resolved.
	FieldPath string
	// Err is the underlying error: a path/shape violation or the original conversion
	// error from a custom unmarshaler or a scalar parse.
	Err error
}

// Error reports only the source and the resolved path; input values are never included.
func (e *NestedFieldError) Error() string {
	if e.FieldPath == "" {
		return fmt.Sprintf("%s: invalid field %q", e.Source, e.Key)
	}
	return fmt.Sprintf("%s: %s", e.Source, e.FieldPath)

}

func (e *NestedFieldError) Unwrap() error { return e.Err }

// NestedBindingErrors aggregates all field errors collected while binding one source
// (query or form). Successful sibling leaves stay bound even when this error is
// returned.
type NestedBindingErrors struct {
	// Source is "query" or "form".
	Source string
	// Fields is the ordered list of field errors, sorted by Source then Key.
	Fields []NestedFieldError
}

// Error joins the contained field errors.
func (e *NestedBindingErrors) Error() string {
	if len(e.Fields) == 0 {
		return e.Source + ": binding failed"
	}
	parts := make([]string, len(e.Fields))
	for i := range e.Fields {
		parts[i] = e.Fields[i].Error()
	}
	return strings.Join(parts, "; ")
}

// Unwrap exposes the field errors so errors.As can find both the aggregate and each
// individual field error, and errors.Is can reach their underlying causes.
func (e *NestedBindingErrors) Unwrap() []error {
	if len(e.Fields) == 0 {
		return nil
	}
	errs := make([]error, len(e.Fields))
	for i := range e.Fields {
		errs[i] = &e.Fields[i]
	}
	return errs
}

// NestedBinder is a Binder that, in addition to the flat binding performed by
// DefaultBinder, understands bracket/dot nested addressing in query strings,
// URL-encoded forms and multipart forms, for example
// "recipients[2].address.zip=104". Path parameters, JSON and XML bodies, method
// selection and the binding source order are handled exactly like DefaultBinder.
//
// Nested addressing only applies to struct destinations; maps keep the flat behavior
// of DefaultBinder. Leaves are merged one at a time: absent fields and pre-existing
// container pointers are left untouched, slices only grow to the largest successfully
// written index, and a failed conversion never partially replaces its leaf.
//
// NestedBinder holds no per-request state and is safe to reuse across requests.
type NestedBinder struct{}

// Bind implements the Binder interface. Path and query binding follow DefaultBinder,
// with query/form inputs additionally supporting nested addressing.
func (b *NestedBinder) Bind(c *Context, target any) error {
	if err := b.bindPathAndQuery(c, target); err != nil {
		req := c.Request()
		if !errors.Is(err, errUnsupportedBindMapValue) || req.ContentLength == 0 {
			return err
		}
		// Form bodies use the same map binding rules. Other bodies have their
		// own decoders, and BindBody handles unsupported media types.
		switch bindBodyMediaType(req) {
		case MIMEApplicationForm, MIMEMultipartForm:
			return err
		}
	}
	return b.BindBody(c, target)
}

// BindQueryParams binds query parameters to target, supporting nested addressing.
func (b *NestedBinder) BindQueryParams(c *Context, target any) error {
	return bindNestedSource(target, c.QueryParams(), nil, "query")
}

// BindBody binds request body contents to target. JSON and XML are decoded exactly
// like DefaultBinder; URL-encoded and multipart forms additionally support nested
// addressing.
func (b *NestedBinder) BindBody(c *Context, target any) (err error) {
	req := c.Request()
	if req.ContentLength == 0 {
		return
	}

	switch bindBodyMediaType(req) {
	case MIMEApplicationJSON:
		if err = c.Echo().JSONSerializer.Deserialize(c, target); err != nil {
			return wrapBindBodyError(err)
		}
	case MIMEApplicationXML, MIMETextXML:
		if err = xml.NewDecoder(req.Body).Decode(target); err != nil {
			return wrapBindBodyError(err)
		}
	case MIMEApplicationForm:
		params, err := c.FormValues()
		if err != nil {
			return wrapBindBodyError(err)
		}
		return bindNestedSource(target, params, nil, "form")
	case MIMEMultipartForm:
		form, err := c.MultipartForm()
		if err != nil {
			return wrapBindBodyError(err)
		}
		return bindNestedSource(target, form.Value, form.File, "form")
	default:
		return &HTTPError{Code: http.StatusUnsupportedMediaType}
	}
	return nil
}

func (b *NestedBinder) bindPathAndQuery(c *Context, target any) error {
	if err := BindPathValues(c, target); err != nil {
		return err
	}
	// Same method gating as DefaultBinder: query params are only auto-bound for
	// GET/DELETE/HEAD/QUERY to avoid precedence clashes with request bodies.
	method := c.Request().Method
	if method == http.MethodGet || method == http.MethodDelete || method == http.MethodHead || method == QUERY {
		return b.BindQueryParams(c, target)
	}
	return nil
}

// --- key parsing -------------------------------------------------------------------

// pathSegment is one parsed element of an input key: either a named struct field or a
// slice index. raw keeps the exact bracket spelling for diagnostics.
type pathSegment struct {
	name  string // field tag value for named segments
	index int    // slice index for indexed segments
	raw   string // exact spelling inside the brackets, e.g. "2" or "02"
}

// parseNestedKey splits "recipients[2].address.zip" into named/indexed segments. The
// first segment and every segment after a dot is a name; "[n]" segments are indexes.
func parseNestedKey(key string) ([]pathSegment, error) {
	if key == "" {
		return nil, errors.New("empty field path")
	}
	var segments []pathSegment
	i := 0
	for i < len(key) {
		start := i
		for i < len(key) && key[i] != '.' && key[i] != '[' {
			i++
		}
		name := key[start:i]
		if name == "" {
			return nil, fmt.Errorf("invalid field path %q", key)
		}
		segments = append(segments, pathSegment{name: name})
		for i < len(key) && key[i] == '[' {
			closeAt := strings.IndexByte(key[i:], ']')
			if closeAt < 0 {
				return nil, fmt.Errorf("invalid field path %q", key)
			}
			raw := key[i+1 : i+closeAt]
			idx, err := parseNestedIndex(raw)
			if err != nil {
				return nil, fmt.Errorf("invalid field path %q: %w", key, err)
			}
			segments = append(segments, pathSegment{index: idx, raw: raw})
			i += closeAt + 1
		}
		if i < len(key) {
			if key[i] != '.' {
				return nil, fmt.Errorf("invalid field path %q", key)
			}
			i++ // consume dot; another name must follow
			if i == len(key) {
				return nil, fmt.Errorf("invalid field path %q", key)
			}
		}
	}
	return segments, nil
}

// parseNestedIndex accepts "0" or decimal non-negative numbers without leading zeros,
// capped at maxNestedIndex.
func parseNestedIndex(raw string) (int, error) {
	if raw == "" {
		return 0, errors.New("empty index")
	}
	if len(raw) > 1 && raw[0] == '0' {
		return 0, fmt.Errorf("index %q has a leading zero", raw)
	}
	n := 0
	for i := 0; i < len(raw); i++ {
		ch := raw[i]
		if ch < '0' || ch > '9' {
			return 0, fmt.Errorf("index %q is not a non-negative decimal integer", raw)
		}
		n = n*10 + int(ch-'0')
		if n > maxNestedIndex {
			return 0, fmt.Errorf("index %q exceeds %d", raw, maxNestedIndex)
		}
	}
	return n, nil
}

// --- struct type metadata ----------------------------------------------------------

// nestedFieldMeta is the resolved target of a tag name within a struct type. indexChain
// crosses anonymous embedded structs (and their pointers); goName is the destination
// field's Go name, with embedded wrappers contributing no path segment.
type nestedFieldMeta struct {
	indexChain []int
	goName     string
	formatTag  string
}

type nestedStructMeta struct {
	fields []nestedStructField
}

type nestedStructField struct {
	meta nestedFieldMeta
	// tag values per source; "-" means the field is explicitly skipped.
	query string
	form  string
	// anonymous fields with binding tags follow the flat binder's special handling.
	anonymous bool
	typ       reflect.Type
	exported  bool
}

var nestedStructCache sync.Map // map[reflect.Type]*nestedStructMeta

func nestedMetaFor(typ reflect.Type) *nestedStructMeta {
	if cached, ok := nestedStructCache.Load(typ); ok {
		return cached.(*nestedStructMeta)
	}
	meta := &nestedStructMeta{}
	for i := 0; i < typ.NumField(); i++ {
		sf := typ.Field(i)
		meta.fields = append(meta.fields, nestedStructField{
			meta:      nestedFieldMeta{indexChain: sf.Index, goName: sf.Name, formatTag: sf.Tag.Get("format")},
			query:     sf.Tag.Get("query"),
			form:      sf.Tag.Get("form"),
			anonymous: sf.Anonymous,
			typ:       sf.Type,
			// PkgPath is non-empty even for exported embedded fields (it carries the
			// embedded type's package path), so exportedness is checked on the name.
			exported: ast.IsExported(sf.Name),
		})
	}
	nestedStructCache.Store(typ, meta)
	return meta
}

// lookupNestedField resolves a tag name to a field, expanding anonymous untagged
// embedded structs exactly like the flat binder.
func lookupNestedField(typ reflect.Type, name, source string) (nestedFieldMeta, bool) {
	meta := nestedMetaFor(typ)
	for i := range meta.fields {
		f := &meta.fields[i]
		tag := f.query
		if source == "form" {
			tag = f.form
		}
		if f.anonymous {
			if tag != "" {
				// Tagged anonymous fields are addressed as ordinary tagged fields.
				if f.exported && tag == name {
					return f.meta, true
				}
				continue
			}
			ft := f.typ
			if ft.Kind() == reflect.Pointer {
				ft = ft.Elem()
			}
			if !f.exported || ft.Kind() != reflect.Struct {
				continue
			}
			if inner, ok := lookupNestedField(ft, name, source); ok {
				return prependIndex(f.meta.indexChain, inner), true
			}
			continue
		}
		if !f.exported || tag == "" || tag == "-" {
			continue
		}
		if tag == name {
			return f.meta, true
		}
	}
	return nestedFieldMeta{}, false
}

func prependIndex(prefix []int, inner nestedFieldMeta) nestedFieldMeta {
	chain := make([]int, 0, len(prefix)+len(inner.indexChain))
	chain = append(chain, prefix...)
	chain = append(chain, inner.indexChain...)
	return nestedFieldMeta{indexChain: chain, goName: inner.goName, formatTag: inner.formatTag}
}

// --- leaf classification -----------------------------------------------------------

// isLeafType reports whether t must be treated as an indivisible leaf: custom
// conversion types, time.Time and multipart file headers. Converter methods are
// commonly declared on the pointer receiver, so the pointer-to-type method set is
// inspected as well.
func isLeafType(t reflect.Type) bool {
	if isFileHeaderType(t) {
		return true
	}
	candidates := []reflect.Type{t}
	if t.Kind() != reflect.Pointer {
		candidates = append(candidates, reflect.PointerTo(t))
	}
	for _, candidate := range candidates {
		if candidate.Implements(reflect.TypeFor[BindUnmarshaler]()) ||
			candidate.Implements(reflect.TypeFor[encoding.TextUnmarshaler]()) ||
			candidate.Implements(reflect.TypeFor[bindMultipleUnmarshaler]()) {
			return true
		}
	}
	return false
}

func isFileHeaderType(t reflect.Type) bool {
	switch t {
	case multipartFileHeaderPointerType,
		multipartFileHeaderSliceType,
		multipartFileHeaderPointerSliceType,
		multipartFileHeaderType:
		return true
	}
	return false
}

// --- planning ----------------------------------------------------------------------

type nestedStep struct {
	isIndex bool
	field   nestedFieldMeta // field step
	index   int             // index step
}

// plannedLeaf is a fully resolved input key ready to be applied.
type plannedLeaf struct {
	key       string
	path      string
	steps     []nestedStep
	leafType  reflect.Type
	formatTag string
}

type nestedEngine struct {
	source string
	values map[string][]string
	files  map[string][]*multipart.FileHeader

	leaves []plannedLeaf
	errors []NestedFieldError
}

func bindNestedSource(target any, values map[string][]string, files map[string][]*multipart.FileHeader, source string) error {
	if target == nil || (len(values) == 0 && len(files) == 0) {
		return nil
	}
	rv := reflect.ValueOf(target)
	if rv.Kind() != reflect.Ptr || rv.IsNil() {
		return ErrBadRequest.Wrap(errors.New("binding element must be a struct"))
	}
	typ := rv.Type().Elem()

	// Maps intentionally keep the flat DefaultBinder behavior; nested map path syntax
	// is not supported.
	if typ.Kind() == reflect.Map {
		if err := bindData(target, values, source, files); err != nil {
			return ErrBadRequest.Wrap(err)
		}
		return nil
	}
	if typ.Kind() != reflect.Struct {
		if source == "query" {
			// Mirror DefaultBinder: incompatible query targets are ignored.
			return nil
		}
		return ErrBadRequest.Wrap(errors.New("binding element must be a struct"))
	}

	eng := &nestedEngine{source: source, values: values, files: files}

	// Input keys are processed in byte order, so diagnostics and per-key first-value
	// selection are deterministic and independent of map iteration.
	keys := make([]string, 0, len(values)+len(files))
	seen := make(map[string]struct{}, len(values)+len(files))
	for k := range values {
		keys = append(keys, k)
		seen[k] = struct{}{}
	}
	for k := range files {
		if _, ok := seen[k]; !ok {
			keys = append(keys, k)
		}
	}
	sort.Strings(keys)

	// Phase 1: parse and resolve every key against the static type metadata. No target
	// mutation happens here.
	for _, key := range keys {
		segments, perr := parseNestedKey(key)
		if perr != nil {
			eng.addError(key, "", perr)
			continue
		}
		eng.resolve(typ, segments, key)
	}

	// Phase 2: detect object shape conflicts (an object receiving both a direct value
	// and descendant paths). The whole conflicting subtree is excluded from application,
	// so it stays in its original state, and each participating key gets an error.
	eng.markConflicts()

	// Phase 3: apply surviving leaves, converting each one atomically before any
	// navigation or allocation, so failures never leave pointers or slice growth.
	for _, leaf := range eng.leaves {
		eng.apply(rv.Elem(), leaf)
	}

	if len(eng.errors) == 0 {
		return nil
	}
	sort.SliceStable(eng.errors, func(i, j int) bool {
		if eng.errors[i].Source != eng.errors[j].Source {
			return eng.errors[i].Source < eng.errors[j].Source
		}
		return eng.errors[i].Key < eng.errors[j].Key
	})
	return ErrBadRequest.Wrap(&NestedBindingErrors{Source: source, Fields: eng.errors})
}

func (e *nestedEngine) addError(key, fieldPath string, err error) {
	e.errors = append(e.errors, NestedFieldError{
		Source:    e.source,
		Key:       key,
		FieldPath: fieldPath,
		Err:       err,
	})
}

// resolve walks the static type graph and either records a plannedLeaf or a field
// error. No reflect.Value mutation takes place.
func (e *nestedEngine) resolve(root reflect.Type, segments []pathSegment, key string) {
	cur := root
	path := ""
	var steps []nestedStep
	formatTag := ""

	for si := range segments {
		seg := segments[si]
		last := si == len(segments)-1

		if cur.Kind() == reflect.Pointer {
			cur = cur.Elem()
		}

		switch cur.Kind() {
		case reflect.Struct:
			if seg.name == "" {
				e.addError(key, path, fmt.Errorf("cannot apply index %q to struct %s", seg.raw, typeName(cur)))
				return
			}
			field, ok := lookupNestedField(cur, seg.name, e.source)
			if !ok {
				e.addError(key, path, fmt.Errorf("unknown field %q in %s", seg.name, typeName(cur)))
				return
			}
			ft := cur.FieldByIndex(field.indexChain).Type
			steps = append(steps, nestedStep{field: field})
			path = joinGoPath(path, field.goName)
			formatTag = field.formatTag
			cur = ft
		case reflect.Slice:
			if seg.name != "" {
				e.addError(key, path, fmt.Errorf("cannot address slice %s with field %q", typeName(cur), seg.name))
				return
			}
			steps = append(steps, nestedStep{isIndex: true, index: seg.index})
			path = fmt.Sprintf("%s[%d]", path, seg.index)
			cur = cur.Elem()
			if cur.Kind() == reflect.Pointer {
				cur = cur.Elem()
			}
		default:
			// Scalar or leaf type received a descendant path.
			e.addError(key, path, fmt.Errorf("field %s is a scalar and cannot have nested fields", relOrRoot(path)))
			return
		}

		if !last && isLeafType(cur) {
			// Custom conversion types and FileHeaders cannot be expanded.
			e.addError(key, path, fmt.Errorf("field %s is a scalar and cannot have nested fields", path))
			return
		}
	}

	e.leaves = append(e.leaves, plannedLeaf{
		key:       key,
		path:      path,
		steps:     steps,
		leafType:  cur,
		formatTag: formatTag,
	})
}

// markConflicts finds planned leaves whose path is both used as a direct value and as a
// prefix of another leaf, and turns every leaf in such a subtree into a field error.
func (e *nestedEngine) markConflicts() {
	conflictRoots := map[string]struct{}{}
	for i := range e.leaves {
		p := e.leaves[i].path
		for j := range e.leaves {
			if i == j {
				continue
			}
			if isPathPrefix(p, e.leaves[j].path) {
				conflictRoots[p] = struct{}{}
				break
			}
		}
	}
	if len(conflictRoots) == 0 {
		return
	}
	survivors := make([]plannedLeaf, 0, len(e.leaves))
	for _, leaf := range e.leaves {
		conflicted := false
		for root := range conflictRoots {
			if leaf.path == root || isPathPrefix(root, leaf.path) {
				conflicted = true
				break
			}
		}
		if conflicted {
			e.addError(leaf.key, leaf.path, errors.New("field receives both a direct value and nested fields"))
			continue
		}
		survivors = append(survivors, leaf)
	}
	e.leaves = survivors
}

func isPathPrefix(prefix, path string) bool {
	return strings.HasPrefix(path, prefix+".") || strings.HasPrefix(path, prefix+"[")
}

// --- application -------------------------------------------------------------------

// apply converts the leaf on a fresh zero staging value first; only a fully successful
// conversion navigates the target (creating nil containers and growing slices) and is
// committed. Failed leaves keep their previous value and never allocate.
func (e *nestedEngine) apply(root reflect.Value, leaf plannedLeaf) {
	texts, hasText := e.values[leaf.key]
	files := e.files[leaf.key]

	if isFileHeaderType(leaf.leafType) {
		if len(files) == 0 {
			if hasText {
				e.addError(leaf.key, leaf.path, fmt.Errorf("field %s expects a file upload", leaf.path))
			}
			return
		}
		dst, ok := e.navigate(root, leaf)
		if !ok {
			e.addError(leaf.key, leaf.path, fmt.Errorf("field %s is not writable", leaf.path))
			return
		}
		if err := assignFileHeader(dst, leaf.leafType, files); err != nil {
			e.addError(leaf.key, leaf.path, err)
		}
		return
	}

	if !hasText {
		// A file key on a non-file field is ignored, matching the flat binder, which
		// only consumes the file map for FileHeader fields.
		return
	}
	if len(texts) == 0 {
		// Valueless entries only feed multi-value unmarshalers, as in the flat binder.
		if !implementsMultiUnmarshaler(leaf.leafType) {
			return
		}
	}

	staging := reflect.New(leaf.leafType).Elem()
	if err := convertNestedLeaf(staging, leaf.leafType, texts, leaf.formatTag); err != nil {
		e.addError(leaf.key, leaf.path, err)
		return
	}

	dst, ok := e.navigate(root, leaf)
	if !ok {
		e.addError(leaf.key, leaf.path, fmt.Errorf("field %s is not writable", leaf.path))
		return
	}
	dst.Set(staging)
}

// navigate follows the planned steps, creating nil container pointers and growing
// slices as needed. It must only be called after the leaf conversion has succeeded.
func (e *nestedEngine) navigate(root reflect.Value, leaf plannedLeaf) (reflect.Value, bool) {
	cur := root
	for si := range leaf.steps {
		step := leaf.steps[si]
		if step.isIndex {
			if cur.Kind() != reflect.Slice {
				return reflect.Value{}, false
			}
			if step.index >= cur.Len() {
				grown := reflect.MakeSlice(cur.Type(), step.index+1, step.index+1)
				reflect.Copy(grown, cur)
				cur.Set(grown)
			}
			cur = cur.Index(step.index)
			if cur.Kind() == reflect.Pointer {
				if cur.IsNil() {
					cur.Set(reflect.New(cur.Type().Elem()))
				}
				cur = cur.Elem()
			}
			continue
		}

		// Field step, potentially crossing anonymous embedded structs/pointers. Go
		// promotes exported fields through (even unexported) anonymous struct embedding,
		// so intermediate steps are not required to be independently settable; only the
		// final leaf is checked below.
		for _, fi := range step.field.indexChain {
			if cur.Kind() == reflect.Pointer {
				if cur.IsNil() {
					if !cur.CanSet() {
						return reflect.Value{}, false
					}
					cur.Set(reflect.New(cur.Type().Elem()))
				}
				cur = cur.Elem()
			}
			if cur.Kind() != reflect.Struct {
				return reflect.Value{}, false
			}
			cur = cur.Field(fi)
		}
		// Dereference container pointers before the next step. Leaves keep their own
		// pointer type so the staging value can be assigned directly.
		if si < len(leaf.steps)-1 && cur.Kind() == reflect.Pointer {
			if cur.IsNil() {
				cur.Set(reflect.New(cur.Type().Elem()))
			}
			cur = cur.Elem()
		}
	}
	if !cur.CanSet() {
		return reflect.Value{}, false
	}
	return cur, true
}

// convertNestedLeaf converts texts into the zero-valued staging value. The caller only
// commits staging after a nil return, so a converter that mutates its receiver and then
// returns an error cannot leak the partial change.
func convertNestedLeaf(staging reflect.Value, dstType reflect.Type, texts []string, formatTag string) error {
	if ok, err := unmarshalInputsToField(dstType.Kind(), texts, staging); ok {
		return err
	}

	if dstType.Kind() == reflect.Slice && !isLeafType(dstType) {
		elemKind := dstType.Elem().Kind()
		slice := reflect.MakeSlice(dstType, len(texts), len(texts))
		for i, text := range texts {
			if err := setWithProperType(elemKind, text, slice.Index(i)); err != nil {
				return err
			}
		}
		staging.Set(slice)
		return nil
	}

	if ok, err := unmarshalInputToField(dstType.Kind(), texts[0], staging, formatTag); ok {
		return err
	}

	return setWithProperType(dstType.Kind(), texts[0], staging)
}

func implementsMultiUnmarshaler(t reflect.Type) bool {
	if t.Implements(reflect.TypeFor[bindMultipleUnmarshaler]()) {
		return true
	}
	if t.Kind() != reflect.Pointer {
		if reflect.PointerTo(t).Implements(reflect.TypeFor[bindMultipleUnmarshaler]()) {
			return true
		}
	}
	return false
}

func assignFileHeader(dst reflect.Value, dstType reflect.Type, files []*multipart.FileHeader) error {
	switch dstType {
	case multipartFileHeaderPointerSliceType:
		dst.Set(reflect.ValueOf(files))
		return nil
	case multipartFileHeaderSliceType:
		headers := make([]multipart.FileHeader, len(files))
		for i, fh := range files {
			headers[i] = *fh
		}
		dst.Set(reflect.ValueOf(headers))
		return nil
	case multipartFileHeaderPointerType:
		dst.Set(reflect.ValueOf(files[0]))
		return nil
	case multipartFileHeaderType:
		return errors.New("binding to multipart.FileHeader struct is not supported, use pointer to struct")
	default:
		return errors.New("field does not accept file uploads")
	}
}

// --- helpers -----------------------------------------------------------------------

func joinGoPath(prefix, name string) string {
	if prefix == "" {
		return name
	}
	return prefix + "." + name
}

func relOrRoot(relPath string) string {
	if relPath == "" {
		return "<root>"
	}
	return relPath
}

func typeName(t reflect.Type) string {
	if t.Name() != "" {
		return t.Name()
	}
	return t.String()
}
