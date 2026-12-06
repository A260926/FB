// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: © 2015 LabStack LLC and Echo contributors

package echo

import (
	"bytes"
	"encoding/json"
	"encoding/xml"
	"errors"
	"fmt"
	"io"
	"mime/multipart"
	"net/http"
	"reflect"
	"sort"
	"strconv"
	"strings"
)

// This file implements the optional, opt-in tracing mode for DefaultBinder.
//
// The traced pipeline mirrors DefaultBinder.Bind's source order and method gate
// (path params -> query params for GET/DELETE/HEAD/QUERY -> request body) but,
// unlike the legacy binder, it records one BindOccurrence per resolved field
// encounter with its source and faithful presence classification (missing /
// explicit zero / empty string / JSON null). An optional OverridePolicy can
// reject a cross-source override; any failure aborts the whole bind and leaves
// the caller's target untouched because all work runs on a deep clone that is
// committed only after every phase succeeds.
//
// The trace intentionally contains only source, canonical field path, wire
// name, presence class and monotonic order. Raw values (passwords, tokens,
// ...) are never recorded.
//
// String sources (path/query/form/header) reuse the exact conversion primitives
// of the legacy binder (setWithProperType, unmarshalInputToField,
// unmarshalInputsToField, ...) so pointers, slices, anonymous embedding and
// custom BindUnmarshaler/TextUnmarshaler behave identically. JSON bodies are
// parsed with encoding/json (the same parser wrapped by DefaultJSONSerializer):
// the document is first inspected as map[string]json.RawMessage for precise
// presence/null tracking and each resolved leaf is decoded with json.Unmarshal,
// so no JSON parser is reimplemented and no new dependency is introduced.

// BindSource identifies the request origin that supplied a binding occurrence.
type BindSource string

const (
	// BindSourcePath is a route path parameter (the `path` or `param` tag).
	BindSourcePath BindSource = "path"
	// BindSourceQuery is a URL query parameter (the `query` tag).
	BindSourceQuery BindSource = "query"
	// BindSourceForm is a form field (the `form` tag; urlencoded or multipart).
	BindSourceForm BindSource = "form"
	// BindSourceHeader is an HTTP header (the `header` tag).
	BindSourceHeader BindSource = "header"
	// BindSourceJSON is a JSON request body (the `json` tag).
	BindSourceJSON BindSource = "json"
	// BindSourceXML is an XML request body.
	BindSourceXML BindSource = "xml"
)

// BindPresence classifies how a field occurrence was present in its source.
// The classification is derived from the raw input token, never from comparing
// the destination value before/after binding.
type BindPresence string

const (
	// BindPresenceAbsent means the field's wire key/token did not exist in the
	// source. It is returned by BindTrace.Presence; absent fields produce no
	// BindOccurrence record.
	BindPresenceAbsent BindPresence = "absent"
	// BindPresenceValue means the field carried a concrete, non-zero-class value.
	BindPresenceValue BindPresence = "value"
	// BindPresenceZero means the source explicitly supplied the target's zero
	// token (e.g. "0", "false", JSON 0/false). The field did appear even though
	// the resulting value equals the Go zero value.
	BindPresenceZero BindPresence = "zero"
	// BindPresenceEmpty means the source supplied an empty string ("" or ?field=).
	BindPresenceEmpty BindPresence = "empty"
	// BindPresenceNull means the source supplied an explicit JSON null.
	BindPresenceNull BindPresence = "null"
)

// BindOccurrence is one observed encounter of a field with a request source.
// It carries no raw value, so traces are safe to log or return to clients.
type BindOccurrence struct {
	// Order is the monotonic, 1-based processing order across the whole bind.
	// Sources are processed in path -> query -> body order; within a source
	// fields are visited in struct declaration order with depth-first anonymous
	// embedding.
	Order int `json:"order"`
	// Source is the request source that supplied this occurrence.
	Source BindSource `json:"source"`
	// FieldPath is the canonical Go struct field path using Go field names,
	// dot-separated (e.g. "EmbedA.DocumentID"). It is the same path used by
	// BindFieldError and BindOverrideError.
	FieldPath string `json:"field"`
	// WireName is the tag/key name used in the request (e.g. "documentID").
	WireName string `json:"wire_name,omitempty"`
	// Presence is the faithful presence class of the raw occurrence.
	Presence BindPresence `json:"presence"`
}

// BindFieldTrace is the override history of a single canonical field path.
type BindFieldTrace struct {
	// FieldPath is the canonical Go struct field path.
	FieldPath string `json:"field"`
	// WireName is the request key/tag name.
	WireName string `json:"wire_name,omitempty"`
	// TypeName is the reflected Go type of the field (e.g. "string", "*int").
	TypeName string `json:"type,omitempty"`
	// Occurrences lists every applied occurrence in processing order.
	Occurrences []BindOccurrence `json:"occurrences"`
	// Final is the last applied occurrence (the winner of the override history).
	Final *BindOccurrence `json:"final,omitempty"`
}

// BindTrace is the result of a successful (or partially observed failed) traced
// binding run.
type BindTrace struct {
	// Records is the flat list of every applied occurrence in global order.
	Records []BindOccurrence `json:"records"`
	// Fields holds one entry per field that received at least one occurrence,
	// in order of first occurrence.
	Fields []BindFieldTrace `json:"fields"`

	// fields indexes Fields by canonical FieldPath for O(1) lookup. It is built
	// by the recorder and never serialized directly.
	fields map[string]*BindFieldTrace
}

// Field returns the per-field trace for the exact canonical FieldPath, or nil.
func (t *BindTrace) Field(fieldPath string) *BindFieldTrace {
	if t == nil || t.fields == nil {
		return nil
	}
	return t.fields[fieldPath]
}

// FindField returns the per-field trace matching a canonical path or a request
// wire name (exact match first, then case-insensitive), or nil.
func (t *BindTrace) FindField(name string) *BindFieldTrace {
	if t == nil {
		return nil
	}
	if f := t.Field(name); f != nil {
		return f
	}
	for i := range t.Fields {
		f := &t.Fields[i]
		if strings.EqualFold(f.FieldPath, name) || strings.EqualFold(f.WireName, name) {
			return f
		}
	}
	return nil
}

// Presence reports the presence class recorded for fieldPath from source.
// BindPresenceAbsent is returned when the field had no occurrence from source.
func (t *BindTrace) Presence(fieldPath string, source BindSource) BindPresence {
	f := t.Field(fieldPath)
	if f == nil {
		return BindPresenceAbsent
	}
	for i := range f.Occurrences {
		if f.Occurrences[i].Source == source {
			return f.Occurrences[i].Presence
		}
	}
	return BindPresenceAbsent
}

// FinalSource returns the source of the last applied occurrence for fieldPath,
// or "" when the field was never bound.
func (t *BindTrace) FinalSource(fieldPath string) BindSource {
	f := t.Field(fieldPath)
	if f == nil || f.Final == nil {
		return ""
	}
	return f.Final.Source
}

// TraceBinder is the optional extension of Binder implemented by DefaultBinder
// that supports source tracing and override policy. Custom Binder
// implementations may implement it too; Context.BindWithTrace asserts this
// interface.
type TraceBinder interface {
	BindTraced(c *Context, target any, opts ...BindTraceOption) (*BindTrace, error)
}

// ErrBindTraceUnsupported is returned by Context.BindWithTrace when the
// configured Binder does not implement TraceBinder.
var ErrBindTraceUnsupported = errors.New("echo: configured Binder does not support traced binding (TraceBinder)")

// BindTraceOption configures a traced binding run.
type BindTraceOption func(*bindTraceConfig)

type bindTraceConfig struct {
	policy OverridePolicy
}

// WithOverridePolicy installs the policy consulted before an occurrence that
// would override a field's current value. A non-nil error aborts the bind;
// the target is left unchanged.
func WithOverridePolicy(policy OverridePolicy) BindTraceOption {
	return func(cfg *bindTraceConfig) {
		cfg.policy = policy
	}
}

// OverrideInfo describes a prospective override passed to an OverridePolicy.
type OverrideInfo struct {
	// FieldPath is the canonical Go field path.
	FieldPath string
	// WireName is the request key/tag name.
	WireName string
	// TargetType is the reflected type of the destination field.
	TargetType reflect.Type
	// Previous is the field's applied occurrence history (oldest first).
	Previous []BindOccurrence
	// Incoming is the occurrence about to be applied.
	Incoming BindOccurrence
}

// OverridePolicy decides whether Incoming may override the field's current
// value. Returning an error rejects the override and fails the whole bind.
type OverridePolicy func(OverrideInfo) error

// ErrBindOverrideDenied is the sentinel error wrapped by built-in override
// rejections. Use errors.Is to detect policy denials.
var ErrBindOverrideDenied = errors.New("echo: bind override denied by policy")

// OverrideRule is a declarative override restriction. A rule matches when all
// non-empty constraints hold.
type OverrideRule struct {
	// Field matches the canonical FieldPath or the request WireName
	// (case-insensitive). Empty matches every field.
	Field string
	// From matches when the field's history contains an applied occurrence from
	// this source (the current winner need not be the only one). Empty matches
	// any previous source.
	From BindSource
	// To matches the incoming source. Empty matches any incoming source.
	To BindSource
}

// DenyOverrides builds an OverridePolicy that rejects every matching override
// with a *BindOverrideError wrapping ErrBindOverrideDenied.
//
// Example — path-owned documentID must never be rewritten by a JSON body:
//
//	echo.DenyOverrides(echo.OverrideRule{
//	    Field: "DocumentID", From: echo.BindSourcePath, To: echo.BindSourceJSON,
//	})
func DenyOverrides(rules ...OverrideRule) OverridePolicy {
	return func(info OverrideInfo) error {
		for _, rule := range rules {
			if overrideRuleMatches(rule, info) {
				return fmt.Errorf("%w: field %s: %s occurrence is not allowed to override history from %s",
					ErrBindOverrideDenied, info.FieldPath, info.Incoming.Source, describePreviousSources(info.Previous, rule.From))
			}
		}
		return nil
	}
}

// DenyFieldOverrides builds a policy that locks the given fields to their first
// applied source: any later occurrence (from any source) is rejected. Field
// names may be canonical paths or wire names.
func DenyFieldOverrides(fields ...string) OverridePolicy {
	rules := make([]OverrideRule, 0, len(fields))
	for _, f := range fields {
		rules = append(rules, OverrideRule{Field: f})
	}
	return DenyOverrides(rules...)
}

func overrideRuleMatches(rule OverrideRule, info OverrideInfo) bool {
	if rule.Field != "" && !bindFieldNameMatches(rule.Field, info.FieldPath, info.WireName) {
		return false
	}
	if rule.To != "" && rule.To != info.Incoming.Source {
		return false
	}
	if rule.From != "" {
		found := false
		for _, prev := range info.Previous {
			if prev.Source == rule.From {
				found = true
				break
			}
		}
		if !found {
			return false
		}
	}
	return true
}

func bindFieldNameMatches(pattern, fieldPath, wireName string) bool {
	if pattern == fieldPath || pattern == wireName {
		return true
	}
	return strings.EqualFold(pattern, fieldPath) || strings.EqualFold(pattern, wireName)
}

func describePreviousSources(previous []BindOccurrence, wanted BindSource) string {
	if wanted != "" {
		return string(wanted)
	}
	if len(previous) == 0 {
		return "(none)"
	}
	return string(previous[len(previous)-1].Source)
}

// BindPathError is implemented by binding errors that can be located on the
// same canonical field-path scheme as the trace.
type BindPathError interface {
	BindFieldPath() string
}

// BindFieldError locates a type-conversion failure at a canonical field path.
type BindFieldError struct {
	// FieldPath is the canonical Go struct field path.
	FieldPath string
	// WireName is the request key/tag name.
	WireName string
	// Source is the request source where conversion failed.
	Source BindSource
	// Err is the underlying conversion error.
	Err error
}

// Error implements error.
func (e *BindFieldError) Error() string {
	if e.WireName != "" && e.WireName != e.FieldPath {
		return fmt.Sprintf("bind %s field %s (request key %q): %v", e.Source, e.FieldPath, e.WireName, e.Err)
	}
	return fmt.Sprintf("bind %s field %s: %v", e.Source, e.FieldPath, e.Err)
}

// Unwrap returns the underlying conversion error.
func (e *BindFieldError) Unwrap() error { return e.Err }

// BindFieldPath returns the canonical field path.
func (e *BindFieldError) BindFieldPath() string { return e.FieldPath }

// StatusCode maps conversion failures to 400 Bad Request, matching the legacy
// binder's error classification.
func (e *BindFieldError) StatusCode() int { return http.StatusBadRequest }

// BindOverrideError reports an override rejected by the configured policy.
type BindOverrideError struct {
	// FieldPath is the canonical Go struct field path.
	FieldPath string
	// WireName is the request key/tag name.
	WireName string
	// Source is the incoming (rejected) source.
	Source BindSource
	// FromSource is the source of the field's last applied occurrence.
	FromSource BindSource
	// Order is the global order of the rejected occurrence.
	Order int
	// PolicyErr is the error returned by a custom policy (nil for the built-in
	// DenyOverrides/DenyFieldOverrides policies).
	PolicyErr error
}

// Error implements error.
func (e *BindOverrideError) Error() string {
	return fmt.Sprintf("bind override denied for field %s (request key %q): %s occurrence #%d cannot override current source %s",
		e.FieldPath, e.WireName, e.Source, e.Order, e.FromSource)
}

// Unwrap exposes ErrBindOverrideDenied and any custom policy error.
func (e *BindOverrideError) Unwrap() error {
	if e.PolicyErr != nil {
		return errors.Join(ErrBindOverrideDenied, e.PolicyErr)
	}
	return ErrBindOverrideDenied
}

// BindFieldPath returns the canonical field path.
func (e *BindOverrideError) BindFieldPath() string { return e.FieldPath }

// StatusCode maps policy rejections to 409 Conflict.
func (e *BindOverrideError) StatusCode() int { return http.StatusConflict }

// BindWithTrace binds path params, query params and the request body into i
// using the default binder's traced mode and returns a BindTrace describing
// every actually assigned field's source and override history.
//
// It follows the same source order, HTTP method gate and media-type dispatch
// as Context.Bind/DefaultBinder.Bind. Unlike Bind, tracing is opt-in via this
// method and an optional OverridePolicy may reject source overrides.
//
// Atomicity: the destination is only modified after the entire bind succeeds;
// a conversion or override error leaves the target with its pre-call content.
//
// The configured Binder must implement TraceBinder (DefaultBinder does).
func (c *Context) BindWithTrace(i any, opts ...BindTraceOption) (*BindTrace, error) {
	if c.echo == nil || c.echo.Binder == nil {
		return nil, ErrBindTraceUnsupported
	}
	tb, ok := c.echo.Binder.(TraceBinder)
	if !ok {
		return nil, ErrBindTraceUnsupported
	}
	return tb.BindTraced(c, i, opts...)
}

// BindTraced implements TraceBinder for DefaultBinder.
func (b *DefaultBinder) BindTraced(c *Context, target any, opts ...BindTraceOption) (*BindTrace, error) {
	if target == nil {
		return nil, errors.New("BindTraced: target must be a non-nil pointer to a struct or map")
	}
	rv := reflect.ValueOf(target)
	if rv.Kind() != reflect.Pointer || rv.IsNil() {
		return nil, errors.New("BindTraced: target must be a non-nil pointer to a struct or map")
	}
	root := rv.Elem()
	if root.Kind() != reflect.Struct && root.Kind() != reflect.Map {
		return nil, fmt.Errorf("BindTraced: target must be pointer to struct or map, got pointer to %s", root.Kind())
	}

	// Bind on a deep clone so a mid-bind conversion/policy failure cannot leave
	// the caller's target partially mutated. The clone is committed wholesale
	// after all phases succeed. The holder makes the stage addressable for every
	// supported root kind (struct and map, including a nil map that the walker
	// allocates).
	cloned := deepCloneBindValue(root)
	stageHolder := reflect.New(root.Type())
	stageHolder.Elem().Set(cloned)
	stage := stageHolder.Elem()

	bt := newBindTracer(opts...)

	// Phase 1: path parameters. The traced engine accepts both the Echo
	// conventional `param` tag and the explicit `path` alias (path wins when
	// both are present on a field).
	pathData := make(map[string][]string, len(c.PathValues()))
	for _, pv := range c.PathValues() {
		pathData[pv.Name] = []string{pv.Value}
	}
	if err := bt.bindMapValue(stage, pathData, BindSourcePath, "param", nil, ""); err != nil {
		return bt.finish(), err
	}

	// Phase 2: query parameters, with the same method gate as
	// bindPathAndQuery (see issue #1670) so POST/PUT bodies do not fight query
	// binding for JSON requests.
	method := c.Request().Method
	if method == http.MethodGet || method == http.MethodDelete || method == http.MethodHead || method == QUERY {
		if err := bt.bindMapValue(stage, c.QueryParams(), BindSourceQuery, "query", nil, ""); err != nil {
			return bt.finish(), err
		}
	}

	// Phase 3: request body.
	if err := bt.bindTracedBody(c, stage); err != nil {
		return bt.finish(), err
	}

	// Commit the staged result onto the caller's target.
	root.Set(stage)
	return bt.finish(), nil
}

// bindTracer accumulates the trace and enforces the override policy.
type bindTracer struct {
	order int
	cfg   bindTraceConfig
	trace *BindTrace
	index map[string]*BindFieldTrace
	paths []string
}

func newBindTracer(opts ...BindTraceOption) *bindTracer {
	cfg := bindTraceConfig{}
	for _, opt := range opts {
		if opt != nil {
			opt(&cfg)
		}
	}
	trace := &BindTrace{fields: make(map[string]*BindFieldTrace)}
	return &bindTracer{cfg: cfg, trace: trace, index: trace.fields}
}

// observe runs the override policy (when the field already has history) and
// records the occurrence. It returns *BindOverrideError when the policy denies.
func (bt *bindTracer) observe(path, wire string, targetType reflect.Type, source BindSource, presence BindPresence) (BindOccurrence, error) {
	bt.order++
	occ := BindOccurrence{
		Order:     bt.order,
		Source:    source,
		FieldPath: path,
		WireName:  wire,
		Presence:  presence,
	}

	ft := bt.index[path]
	var previous []BindOccurrence
	if ft != nil {
		previous = append([]BindOccurrence(nil), ft.Occurrences...)
	}

	if len(previous) > 0 && bt.cfg.policy != nil {
		info := OverrideInfo{
			FieldPath:  path,
			WireName:   wire,
			TargetType: targetType,
			Previous:   previous,
			Incoming:   occ,
		}
		if err := bt.cfg.policy(info); err != nil {
			from := BindSource("")
			if n := len(previous); n > 0 {
				from = previous[n-1].Source
			}
			return occ, &BindOverrideError{
				FieldPath:  path,
				WireName:   wire,
				Source:     source,
				FromSource: from,
				Order:      occ.Order,
				PolicyErr:  err,
			}
		}
	}

	if ft == nil {
		ft = &BindFieldTrace{
			FieldPath: path,
			WireName:  wire,
			TypeName:  bindReflectTypeName(targetType),
		}
		bt.index[path] = ft
		bt.paths = append(bt.paths, path)
	}
	ft.Occurrences = append(ft.Occurrences, occ)
	final := occ
	ft.Final = &final
	bt.trace.Records = append(bt.trace.Records, occ)
	return occ, nil
}

// finish materializes the value-style Fields slice and returns the trace.
func (bt *bindTracer) finish() *BindTrace {
	if bt.trace.Fields == nil {
		bt.trace.Fields = make([]BindFieldTrace, 0, len(bt.paths))
		for _, path := range bt.paths {
			bt.trace.Fields = append(bt.trace.Fields, *bt.index[path])
		}
	}
	return bt.trace
}

func bindReflectTypeName(t reflect.Type) string {
	if t == nil {
		return ""
	}
	return t.String()
}

// bindMapValue is the tracing counterpart of bindData for string-map sources
// (path/query/form/header). It walks struct metadata (including anonymous
// embedding recursion), records every resolved occurrence, applies the policy
// before mutation and reuses the legacy conversion dispatch.
func (bt *bindTracer) bindMapValue(dst reflect.Value, data map[string][]string, source BindSource, tag string, files map[string][]*multipart.FileHeader, prefix string) error {
	if destinationIsEmpty(dst) || (len(data) == 0 && len(files) == 0) {
		return nil
	}
	typ := dst.Type()

	// Map destinations: mirror bindData's limited map support while tracing keys.
	if typ.Kind() == reflect.Map && typ.Key().Kind() == reflect.String {
		return bt.bindMapDestination(dst, data, source, prefix)
	}

	if typ.Kind() != reflect.Struct {
		if tag == "param" || tag == "query" || tag == "header" {
			// Incompatible type; data is probably meant for the body (same as bindData).
			return nil
		}
		return errors.New("binding element must be a struct")
	}

	meta := bindMetaFor(typ)
	hasFiles := len(files) > 0

	for fi := range meta.fields {
		fm := &meta.fields[fi]
		field := dst.Field(fm.index)
		fieldPath := joinBindPath(prefix, fm.fieldName)

		// Unexported fields are read-only through reflection; the legacy binder
		// skips them the same way (see the CanSet check in bindData).
		if !field.CanSet() {
			continue
		}

		live := field
		if fm.anonymous && live.Kind() == reflect.Pointer {
			// Allocate nil anonymous pointer embeds so their promoted fields are
			// reachable (the legacy walker skips a nil anonymous pointer).
			if live.IsNil() {
				live.Set(reflect.New(live.Type().Elem()))
			}
			live = live.Elem()
		}
		if !live.CanSet() {
			continue
		}
		liveKind := live.Kind()
		// Shared tag resolution with the legacy binder: for the path source
		// ("param") this honors the explicit `path` alias before `param`.
		wire := fm.tagName(tag)

		if fm.anonymous && liveKind == reflect.Struct && wire != "" {
			return &BindFieldError{FieldPath: fieldPath, WireName: wire, Source: source, Err: errors.New("query/param/form tags are not allowed with anonymous struct field")}
		}

		if wire == "" {
			// Untagged field: recurse into ordinary structs so tagged leaves in
			// anonymous embeds (and named struct fields) are bound, matching bindData.
			if _, ok := field.Addr().Interface().(BindUnmarshaler); !ok && liveKind == reflect.Struct {
				if err := bt.bindMapValue(live, data, source, tag, files, fieldPath); err != nil {
					return err
				}
			}
			continue
		}

		if hasFiles {
			if ok, err := isFieldMultipartFile(field.Type()); err != nil {
				return &BindFieldError{FieldPath: fieldPath, WireName: wire, Source: source, Err: err}
			} else if ok {
				if setMultipartFileHeaderTypes(field, wire, files) {
					if _, err := bt.observe(fieldPath, wire, field.Type(), source, BindPresenceValue); err != nil {
						return err
					}
					continue
				}
			}
		}

		values, exists := lookupBindData(data, wire)
		if !exists {
			continue
		}

		// Match bindData's special case: a present key with an empty value slice
		// is ignored unless the field supports multi-value unmarshalling.
		if len(values) == 0 {
			value := live
			if live.Kind() != reflect.Pointer {
				value = live.Addr()
			}
			if _, multiple := value.Interface().(bindMultipleUnmarshaler); !multiple {
				continue
			}
		}

		presence := classifyStringPresence(live.Type(), values)
		if _, err := bt.observe(fieldPath, wire, live.Type(), source, presence); err != nil {
			return err
		}

		if err := applyTracedMapField(fm, live, values); err != nil {
			return &BindFieldError{FieldPath: fieldPath, WireName: wire, Source: source, Err: err}
		}
	}
	return nil
}

func destinationIsEmpty(dst reflect.Value) bool {
	return !dst.IsValid() || (dst.Kind() == reflect.Pointer && dst.IsNil())
}

// bindMapDestination ports bindData's map branch with per-key trace records.
func (bt *bindTracer) bindMapDestination(dst reflect.Value, data map[string][]string, source BindSource, prefix string) error {
	keyType, elemType := dst.Type().Key(), dst.Type().Elem()
	stringType := reflect.TypeFor[string]()
	bindsSlice := elemType.Kind() == reflect.Slice && reflect.TypeFor[[]string]().AssignableTo(elemType)
	if !bindsSlice && !stringType.AssignableTo(elemType) {
		return errUnsupportedBindMapValue
	}
	if dst.IsNil() {
		dst.Set(reflect.MakeMap(dst.Type()))
	}

	keys := make([]string, 0, len(data))
	for key := range data {
		keys = append(keys, key)
	}
	sort.Strings(keys) // deterministic trace/order for map targets

	for _, key := range keys {
		values := data[key]
		if len(values) == 0 && !bindsSlice {
			continue
		}
		fieldPath := joinBindPath(prefix, key)
		if _, err := bt.observe(fieldPath, key, dst.Type(), source, classifyStringPresence(elemType, values)); err != nil {
			return err
		}

		mapKey := reflect.ValueOf(key)
		if keyType != stringType {
			mapKey = mapKey.Convert(keyType)
		}
		if bindsSlice {
			dst.SetMapIndex(mapKey, reflect.ValueOf(values))
		} else {
			// Scalar/any destinations receive only the first value, as in bindData.
			dst.SetMapIndex(mapKey, reflect.ValueOf(values[0]))
		}
	}
	return nil
}

// applyTracedMapField runs the same conversion dispatch as bindData for one
// resolved field. It returns the raw conversion error; the caller attaches the
// canonical field path.
func applyTracedMapField(fm *bindFieldMeta, field reflect.Value, values []string) error {
	if len(values) == 0 {
		value := field
		if field.Kind() != reflect.Pointer {
			value = field.Addr()
		}
		if _, multiple := value.Interface().(bindMultipleUnmarshaler); !multiple {
			return nil
		}
	}

	// Custom multi-value unmarshallers (including aliases to slice types).
	if ok, err := unmarshalInputsToField(fm.fieldKind, values, field); ok {
		return err
	}

	// Single-value unmarshallers / typed conversions.
	if ok, err := unmarshalInputToField(fm.fieldKind, values[0], field, fm.formatTag); ok {
		return err
	}

	// Handle pointer-to-slice destinations such as *[]string.
	kind := field.Kind()
	if kind == reflect.Pointer {
		kind = field.Elem().Kind()
		field = field.Elem()
	}

	if kind == reflect.Slice {
		sliceOf := field.Type().Elem().Kind()
		numElems := len(values)
		slice := reflect.MakeSlice(field.Type(), numElems, numElems)
		for j := range numElems {
			if err := setWithProperType(sliceOf, values[j], slice.Index(j)); err != nil {
				return err
			}
		}
		field.Set(slice)
		return nil
	}

	return setWithProperType(kind, values[0], field)
}

func lookupBindData(data map[string][]string, name string) ([]string, bool) {
	if values, ok := data[name]; ok {
		return values, true
	}
	// url params are bound case-sensitively by the map lookup but bindData also
	// performs a case-insensitive fallback; keep the same behavior.
	for key, values := range data {
		if strings.EqualFold(key, name) {
			return values, true
		}
	}
	return nil, false
}

// classifyStringPresence derives the presence class of a string-map occurrence
// from its raw tokens and the destination type. It never inspects the target's
// current or final value.
func classifyStringPresence(targetType reflect.Type, values []string) BindPresence {
	if len(values) == 0 {
		return BindPresenceEmpty
	}
	hasNonEmptyToken := false
	for _, v := range values {
		if v != "" {
			hasNonEmptyToken = true
			break
		}
	}
	if !hasNonEmptyToken {
		return BindPresenceEmpty
	}

	// A single token that parses to the target's zero value is an explicit zero.
	if len(values) == 1 {
		t := targetType
		for t != nil && t.Kind() == reflect.Pointer {
			t = t.Elem()
		}
		if t != nil && isZeroStringToken(t, values[0]) {
			return BindPresenceZero
		}
	}
	return BindPresenceValue
}

func isZeroStringToken(t reflect.Type, token string) bool {
	switch t.Kind() {
	case reflect.Bool:
		b, err := strconv.ParseBool(token)
		return err == nil && !b
	case reflect.Int, reflect.Int8, reflect.Int16, reflect.Int32, reflect.Int64:
		n, err := strconv.ParseInt(token, 10, 64)
		return err == nil && n == 0
	case reflect.Uint, reflect.Uint8, reflect.Uint16, reflect.Uint32, reflect.Uint64:
		n, err := strconv.ParseUint(token, 10, 64)
		return err == nil && n == 0
	case reflect.Float32, reflect.Float64:
		f, err := strconv.ParseFloat(token, 64)
		return err == nil && f == 0
	default:
		return false
	}
}

// bindTracedBody dispatches the body phase like BindBody, but routes JSON and
// form data through the tracking engine. The body is read once and replayed via
// an in-memory reader so form parsing helpers observe the same bytes.
func (bt *bindTracer) bindTracedBody(c *Context, stage reflect.Value) error {
	req := c.Request()
	if req.ContentLength == 0 {
		return nil
	}

	mediaType := bindBodyMediaType(req)
	body, err := io.ReadAll(req.Body)
	if err != nil {
		if StatusCode(err) != 0 {
			return err
		}
		return ErrBadRequest.Wrap(err)
	}
	// Replay the body for request form parsing (ParseForm/ParseMultipartForm).
	req.Body = io.NopCloser(bytes.NewReader(body))

	switch mediaType {
	case MIMEApplicationJSON:
		return bt.bindJSONBody(body, stage)
	case MIMEApplicationXML, MIMETextXML:
		// Reuse the standard XML decoder exactly as BindBody does. XML is not
		// field-tracked in this mode; path/query history is still recorded.
		decoder := xml.NewDecoder(bytes.NewReader(body))
		if err := decoder.Decode(stage.Addr().Interface()); err != nil {
			return wrapBindBodyError(err)
		}
		return nil
	case MIMEApplicationForm:
		params, err := c.FormValues()
		if err != nil {
			return wrapBindBodyError(err)
		}
		return bt.bindMapValue(stage, params, BindSourceForm, "form", nil, "")
	case MIMEMultipartForm:
		form, err := c.MultipartForm()
		if err != nil {
			return wrapBindBodyError(err)
		}
		return bt.bindMapValue(stage, form.Value, BindSourceForm, "form", form.File, "")
	default:
		return &HTTPError{Code: http.StatusUnsupportedMediaType}
	}
}

// bindJSONBody parses the JSON document into a raw-token index (using
// encoding/json, the same parser as DefaultJSONSerializer) and walks the
// struct metadata to emit occurrences and decode leaves.
func (bt *bindTracer) bindJSONBody(body []byte, dst reflect.Value) error {
	var top map[string]json.RawMessage
	if err := json.Unmarshal(body, &top); err != nil {
		return wrapBindBodyError(err)
	}
	if dst.Kind() == reflect.Map {
		return bt.bindJSONMapDestination(top, dst)
	}
	return bt.bindJSONObject(dst, top, "")
}

func (bt *bindTracer) bindJSONMapDestination(obj map[string]json.RawMessage, dst reflect.Value) error {
	keys := make([]string, 0, len(obj))
	for key := range obj {
		keys = append(keys, key)
	}
	sort.Strings(keys)

	elemType := dst.Type().Elem()
	for _, key := range keys {
		raw := obj[key]
		if _, err := bt.observe(key, key, dst.Type(), BindSourceJSON, classifyJSONRaw(raw)); err != nil {
			return err
		}
		value := reflect.New(elemType).Elem()
		if err := json.Unmarshal(raw, value.Addr().Interface()); err != nil {
			return &BindFieldError{FieldPath: key, WireName: key, Source: BindSourceJSON, Err: err}
		}
		dst.SetMapIndex(reflect.ValueOf(key), value)
	}
	return nil
}

// bindJSONObject walks one JSON object level against a struct type. obj maps
// wire keys to raw JSON tokens; prefix is the canonical Go path of dst.
func (bt *bindTracer) bindJSONObject(dst reflect.Value, obj map[string]json.RawMessage, prefix string) error {
	if dst.Kind() == reflect.Pointer {
		if dst.IsNil() {
			dst.Set(reflect.New(dst.Type().Elem()))
		}
		dst = dst.Elem()
	}
	if dst.Kind() != reflect.Struct {
		return nil
	}

	meta := bindMetaFor(dst.Type())
	for fi := range meta.fields {
		fm := &meta.fields[fi]
		field := dst.Field(fm.index)
		fieldPath := joinBindPath(prefix, fm.fieldName)

		// Skip unexported fields exactly like the map walker.
		if !field.CanSet() {
			continue
		}

		jsonName, ignored := parseJSONFieldTag(fm.jsonTag)

		// Anonymous embedded structs without an explicit JSON name are promoted
		// into the current object level (mirrors encoding/json promotion).
		if fm.anonymous && !ignored && jsonName == "" {
			live := field
			if live.Kind() == reflect.Pointer {
				if live.IsNil() {
					live.Set(reflect.New(live.Type().Elem()))
				}
				live = live.Elem()
			}
			if live.Kind() == reflect.Struct && live.CanSet() {
				if err := bt.bindJSONObject(live, obj, fieldPath); err != nil {
					return err
				}
			}
			continue
		}

		if ignored {
			continue
		}

		wire := jsonName
		if wire == "" {
			wire = fm.fieldName // encoding/json falls back to the Go field name
		}

		raw, _, ok := lookupJSONKey(obj, wire)
		if !ok {
			continue // missing from this JSON source
		}

		// Descend into plain struct objects so nested/embedded leaves share the
		// canonical path scheme used by the map phases. Types implementing
		// json.Unmarshaler are decoded as a single leaf.
		if child, ok := jsonObjectChild(field, raw); ok {
			if err := bt.bindJSONObject(child, mustUnmarshalRawObject(raw), fieldPath); err != nil {
				return err
			}
			continue
		}

		if err := bt.applyJSONLeaf(fieldPath, wire, field, raw); err != nil {
			return err
		}
	}
	return nil
}

// jsonObjectChild returns the addressable struct value to descend into when
// raw is a JSON object and field is a plain struct (or nil/non-nil pointer to
// one) that does not implement json.Unmarshaler. It returns ok=false for
// scalar/slice/map fields, null tokens and unmarshaler types.
func jsonObjectChild(field reflect.Value, raw json.RawMessage) (reflect.Value, bool) {
	if !isJSONObjectToken(raw) {
		return reflect.Value{}, false
	}
	structVal := field
	for structVal.Kind() == reflect.Pointer {
		if structVal.IsNil() {
			// Allocate so the recursion can populate the pointed-to struct.
			structVal.Set(reflect.New(structVal.Type().Elem()))
		}
		structVal = structVal.Elem()
	}
	if structVal.Kind() != reflect.Struct {
		return reflect.Value{}, false
	}
	if _, ok := structVal.Addr().Interface().(json.Unmarshaler); ok {
		return reflect.Value{}, false
	}
	return structVal, true
}

func mustUnmarshalRawObject(raw json.RawMessage) map[string]json.RawMessage {
	var child map[string]json.RawMessage
	if err := json.Unmarshal(raw, &child); err != nil {
		// jsonObjectChild only accepts '{' tokens; a valid object token always
		// unmarshals into the raw-message map.
		return map[string]json.RawMessage{}
	}
	return child
}

func (bt *bindTracer) applyJSONLeaf(fieldPath, wire string, field reflect.Value, raw json.RawMessage) error {
	presence := classifyJSONRaw(raw)
	if _, err := bt.observe(fieldPath, wire, field.Type(), BindSourceJSON, presence); err != nil {
		return err
	}
	if err := json.Unmarshal(raw, field.Addr().Interface()); err != nil {
		return &BindFieldError{FieldPath: fieldPath, WireName: wire, Source: BindSourceJSON, Err: err}
	}
	return nil
}

func parseJSONFieldTag(rawTag string) (name string, ignored bool) {
	if rawTag == "" {
		return "", false
	}
	name, _, _ = strings.Cut(rawTag, ",")
	if name == "-" {
		return "", true
	}
	return name, false
}

func lookupJSONKey(obj map[string]json.RawMessage, name string) (json.RawMessage, string, bool) {
	if raw, ok := obj[name]; ok {
		return raw, name, true
	}
	for key, raw := range obj {
		if strings.EqualFold(key, name) {
			return raw, key, true
		}
	}
	return nil, "", false
}

func isJSONObjectToken(raw json.RawMessage) bool {
	s := strings.TrimSpace(string(raw))
	return len(s) > 0 && s[0] == '{'
}

// classifyJSONRaw derives presence from the raw JSON token itself. Null and
// empty-string are exact token classes; zero-valued tokens are recognized
// syntactically so an explicit 0/false is not confused with a missing field.
func classifyJSONRaw(raw json.RawMessage) BindPresence {
	s := strings.TrimSpace(string(raw))
	switch s {
	case "null":
		return BindPresenceNull
	case `""`:
		return BindPresenceEmpty
	case "false", "0", "-0", "0.0", "-0.0", "0e0", "0E0":
		return BindPresenceZero
	}
	if n, err := strconv.ParseFloat(s, 64); err == nil && n == 0 && isJSONNumberToken(s) {
		return BindPresenceZero
	}
	return BindPresenceValue
}

func isJSONNumberToken(s string) bool {
	if s == "" {
		return false
	}
	// JSON numbers start with '-' or a digit.
	r := s[0]
	return r == '-' || (r >= '0' && r <= '9')
}

func joinBindPath(prefix, name string) string {
	if prefix == "" {
		return name
	}
	return prefix + "." + name
}

// bindCloneKey identifies a reference value in the source graph for cycle-safe
// deep cloning.
type bindCloneKey struct {
	kind reflect.Kind
	ptr  uintptr
}

// deepCloneBindValue returns a deep, independently mutable copy of v for the
// binding stage. Struct values are copied wholesale (preserving unexported
// fields such as time.Time's location) and exported reference-typed fields are
// recursively cloned. Cycles through pointers/slices/maps are preserved via a
// memo.
func deepCloneBindValue(v reflect.Value) reflect.Value {
	cloner := &bindValueCloner{seen: make(map[bindCloneKey]reflect.Value)}
	return cloner.clone(v)
}

type bindValueCloner struct {
	seen map[bindCloneKey]reflect.Value
}

func (cl *bindValueCloner) clone(v reflect.Value) reflect.Value {
	if !v.IsValid() {
		return v
	}
	switch v.Kind() {
	case reflect.Pointer:
		if v.IsNil() {
			return reflect.Zero(v.Type())
		}
		key := bindCloneKey{kind: reflect.Pointer, ptr: v.Pointer()}
		if cached, ok := cl.seen[key]; ok {
			return cached
		}
		copied := reflect.New(v.Type().Elem())
		cl.seen[key] = copied
		copied.Elem().Set(cl.clone(v.Elem()))
		return copied

	case reflect.Interface:
		if v.IsNil() {
			return reflect.Zero(v.Type())
		}
		copied := reflect.New(v.Type()).Elem()
		copied.Set(cl.clone(v.Elem()))
		return copied

	case reflect.Slice:
		if v.IsNil() {
			return reflect.Zero(v.Type())
		}
		key := bindCloneKey{kind: reflect.Slice, ptr: v.Pointer()}
		if cached, ok := cl.seen[key]; ok {
			return cached
		}
		copied := reflect.MakeSlice(v.Type(), v.Len(), v.Len())
		cl.seen[key] = copied
		for i := 0; i < v.Len(); i++ {
			copied.Index(i).Set(cl.clone(v.Index(i)))
		}
		return copied

	case reflect.Map:
		if v.IsNil() {
			return reflect.Zero(v.Type())
		}
		key := bindCloneKey{kind: reflect.Map, ptr: v.Pointer()}
		if cached, ok := cl.seen[key]; ok {
			return cached
		}
		copied := reflect.MakeMapWithSize(v.Type(), v.Len())
		cl.seen[key] = copied
		iter := v.MapRange()
		for iter.Next() {
			copied.SetMapIndex(cl.clone(iter.Key()), cl.clone(iter.Value()))
		}
		return copied

	case reflect.Struct:
		copied := reflect.New(v.Type()).Elem()
		// Whole-value copy also carries unexported fields (e.g. time.Time.loc).
		copied.Set(v)
		for i := 0; i < v.NumField(); i++ {
			field := copied.Field(i)
			if !field.CanSet() {
				continue // unexported field: already copied by the whole-value Set
			}
			field.Set(cl.clone(field))
		}
		return copied

	default:
		return v
	}
}
