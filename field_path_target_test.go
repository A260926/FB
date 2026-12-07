// Copyright 2016 Qiang Xue. All rights reserved.
// Use of this source code is governed by a MIT-style
// license that can be found in the LICENSE file.

package validation

import (
	"context"
	"errors"
	"sync"
	"sync/atomic"
	"testing"

	"github.com/stretchr/testify/assert"
)

// ---- FieldPath test fixtures (names stay fp-prefixed to avoid collisions
// with the shared package test helpers and models). ----

type fpAddr struct {
	Street string `json:"street"`
	City   string `json:"city"`
}

type FpEmbed struct {
	Inside string `json:"inside"`
}

type FpEmbedPtr struct {
	Deep string `json:"deep"`
}

type fpRow struct {
	Code   string  `json:"code"`
	Must   bool    `json:"must"`
	Amount int     `json:"amount"`
	Addr   fpAddr  `json:"addr"`
	Home   *fpAddr `json:"home"`
	secret string  // unexported: selectors must reject it
}

type fpNode struct {
	Name string  `json:"name"`
	Next *fpNode `json:"next"`
}

type fpForm struct {
	Title string `json:"title"`
	FpEmbed
	*FpEmbedPtr
	Rows    []fpRow             `json:"rows"`
	Array   [2]fpRow            `json:"array"`
	PtrRows []*fpRow            `json:"ptr_rows"`
	ByCode  map[string]fpRow    `json:"by_code"`
	Dots    map[string]string   `json:"dots"`
	Tags    map[string][]string `json:"tags"`
	NullRow *fpRow              `json:"null_row"`
	Node    *fpNode             `json:"node"`
}

type fpErrEmailRow struct {
	Email string `json:"email"`
}

type fpErrEmailForm struct {
	Rows []fpErrEmailRow `json:"rows"`
}

type fpDotLimitRow struct {
	Limit int `json:"limit"`
}

type fpDotLimitForm struct {
	ByCode map[string]fpDotLimitRow `json:"by_code"`
}

type fpCtxKey struct{}

// fpLeafError walks a nested Errors tree following keys and returns the error
// stored at the final key. A missing path returns nil (valid leaves contribute
// no key); a present value that is not an Errors at an intermediate level is a
// shape failure.
func fpLeafError(t *testing.T, err error, keys ...string) error {
	t.Helper()
	current, ok := err.(Errors)
	if !ok {
		t.Fatalf("expected root Errors, got %T: %v", err, err)
		return nil
	}
	for i, key := range keys {
		if i == len(keys)-1 {
			return current[key]
		}
		raw, exists := current[key]
		if !exists || raw == nil {
			return nil
		}
		next, ok := raw.(Errors)
		if !ok {
			t.Fatalf("expected nested Errors at key %q while walking %v", key, current)
			return nil
		}
		current = next
	}
	return nil
}

// fpAssertInternal asserts that err reaches the caller as an InternalError.
func fpAssertInternal(t *testing.T, err error) InternalError {
	t.Helper()
	var ie InternalError
	if !errors.As(err, &ie) {
		t.Fatalf("expected InternalError, got %T: %v", err, err)
	}
	if ie.InternalError() == nil {
		t.Fatalf("InternalError wraps nil: %v", err)
	}
	return ie
}

// fpCountRule returns a By rule that counts every invocation.
func fpCountRule(counter *int) Rule {
	return By(func(interface{}) error {
		*counter++
		return nil
	})
}

// TestFieldPathSelectors covers selector parsing and traversal semantics:
// wildcards, explicit indexes and keys, quoted dot keys, ordering, mixed
// containers, non-addressable map values, nil branches, embedded fields,
// syntax/resolution errors and configuration conflicts.
func TestFieldPathSelectors(t *testing.T) {
	t.Run("wildcard slice expands in index order with typed path", func(t *testing.T) {
		var values []string
		var indexes []int
		var paths [][]interface{}
		var parents []interface{}
		cfg := FieldPath("Rows[*].Code", WithContext(func(ctx context.Context, value interface{}) error {
			loc, ok := LocationFromContext(ctx)
			if !assert.True(t, ok) {
				return nil
			}
			values = append(values, value.(string))
			indexes = append(indexes, loc.Path[1].(int))
			paths = append(paths, append([]interface{}{}, loc.Path...))
			parents = append(parents, loc.Parent)
			return nil
		}))
		form := &fpForm{Rows: []fpRow{{Code: "a"}, {Code: "bb"}, {Code: "ccc"}}}

		assert.NoError(t, ValidateStructWithContext(context.Background(), form, cfg))
		assert.Equal(t, []string{"a", "bb", "ccc"}, values)
		assert.Equal(t, []int{0, 1, 2}, indexes)
		assert.Equal(t, [][]interface{}{
			{"rows", 0, "code"},
			{"rows", 1, "code"},
			{"rows", 2, "code"},
		}, paths)
		for i := range form.Rows {
			assert.Equal(t, form.Rows[i], parents[i])
		}
	})

	t.Run("explicit slice index targets one leaf", func(t *testing.T) {
		calls := 0
		cfg := FieldPath("Rows[1].Code", fpCountRule(&calls))
		form := &fpForm{Rows: []fpRow{{Code: "a"}, {Code: "b"}, {Code: "c"}}}
		assert.NoError(t, ValidateStruct(form, cfg))
		assert.Equal(t, 1, calls)

		bad := &fpForm{Rows: []fpRow{{Code: "a"}, {Code: ""}}}
		err := ValidateStruct(bad, FieldPath("Rows[1].Code", Required))
		assert.NotNil(t, fpLeafError(t, err, "rows", "1", "code"))
		assert.Nil(t, fpLeafError(t, err, "rows", "0", "code"))
	})

	t.Run("array index works", func(t *testing.T) {
		var got string
		cfg := FieldPath("Array[1].Code", By(func(v interface{}) error {
			got = v.(string)
			return nil
		}))
		form := &fpForm{Array: [2]fpRow{{Code: "first"}, {Code: "second"}}}
		assert.NoError(t, ValidateStruct(form, cfg))
		assert.Equal(t, "second", got)
	})

	t.Run("JSON quoted key keeps dots inside one map key", func(t *testing.T) {
		form := &fpForm{Dots: map[string]string{"a.b": "value", "c": "other"}}
		var got string
		cfg := FieldPath(`Dots["a.b"]`, By(func(v interface{}) error {
			got = v.(string)
			return nil
		}))
		assert.NoError(t, ValidateStruct(form, cfg))
		assert.Equal(t, "value", got)

		bad := &fpForm{Dots: map[string]string{"a.b": ""}}
		err := ValidateStruct(bad, FieldPath(`Dots["a.b"]`, Required))
		assert.NotNil(t, fpLeafError(t, err, "dots", "a.b"))
		top := err.(Errors)["dots"].(Errors)
		assert.Contains(t, top, "a.b")
		assert.NotContains(t, top, "a")
	})

	t.Run("map of non-addressable struct values is traversable", func(t *testing.T) {
		form := &fpForm{ByCode: map[string]fpRow{"a.b": {Code: "row", Must: true}}}
		var parent interface{}
		var root interface{}
		cfg := FieldPath(`ByCode["a.b"].Code`, WithContext(func(ctx context.Context, value interface{}) error {
			loc, ok := LocationFromContext(ctx)
			if !assert.True(t, ok) {
				return nil
			}
			root = loc.Root
			parent = loc.Parent
			assert.Equal(t, "row", value)
			assert.Equal(t, []interface{}{"by_code", "a.b", "code"}, loc.Path)
			return nil
		}))
		assert.NoError(t, ValidateStructWithContext(context.Background(), form, cfg))
		assert.Equal(t, form, root)
		assert.Equal(t, fpRow{Code: "row", Must: true}, parent)

		// Deeper into a struct value held by a map.
		var addrParent interface{}
		addrForm := &fpForm{ByCode: map[string]fpRow{"k": {Addr: fpAddr{Street: "Main", City: "NYC"}}}}
		addrCfg := FieldPath(`ByCode["k"].Addr.Street`, WithContext(func(ctx context.Context, _ interface{}) error {
			loc, _ := LocationFromContext(ctx)
			addrParent = loc.Parent
			return nil
		}))
		assert.NoError(t, ValidateStruct(addrForm, addrCfg))
		assert.Equal(t, fpAddr{Street: "Main", City: "NYC"}, addrParent)
	})

	t.Run("wildcard map expands in UTF-8 byte order", func(t *testing.T) {
		form := &fpForm{ByCode: map[string]fpRow{
			"é": {Code: "é"},
			"a": {Code: "a"},
			"ä": {Code: "ä"},
		}}
		var order []string
		cfg := FieldPath("ByCode[*].Code", WithContext(func(ctx context.Context, _ interface{}) error {
			loc, _ := LocationFromContext(ctx)
			order = append(order, loc.Path[1].(string))
			return nil
		}))
		assert.NoError(t, ValidateStruct(form, cfg))
		// Byte order: "a" (0x61) < "ä" (0xC3 0xA4) < "é" (0xC3 0xA9).
		assert.Equal(t, []string{"a", "ä", "é"}, order)
	})

	t.Run("multiple brackets per segment mix map and slice", func(t *testing.T) {
		form := &fpForm{Tags: map[string][]string{"t": {"one", "two"}}}
		var got string
		explicit := FieldPath(`Tags["t"][0]`, By(func(v interface{}) error {
			got = v.(string)
			return nil
		}))
		assert.NoError(t, ValidateStruct(form, explicit))
		assert.Equal(t, "one", got)

		var paths [][]interface{}
		wildcard := FieldPath(`Tags[*][*]`, WithContext(func(ctx context.Context, _ interface{}) error {
			loc, _ := LocationFromContext(ctx)
			paths = append(paths, append([]interface{}{}, loc.Path...))
			return nil
		}))
		assert.NoError(t, ValidateStruct(form, wildcard))
		assert.Equal(t, [][]interface{}{
			{"tags", "t", 0},
			{"tags", "t", 1},
		}, paths)
	})

	t.Run("named string map keys and pointer containers", func(t *testing.T) {
		type fpKey string
		type fpContainer struct {
			Items *[]fpRow `json:"items"`
		}
		rows := []fpRow{{Code: "a"}, {Code: "b"}}
		container := &fpContainer{Items: &rows}
		var values []string
		cfg := FieldPath("Items[*].Code", By(func(v interface{}) error {
			values = append(values, v.(string))
			return nil
		}))
		assert.NoError(t, ValidateStruct(container, cfg))
		assert.Equal(t, []string{"a", "b"}, values)

		named := map[fpKey]fpRow{fpKey("k"): {Code: "named"}}
		var got string
		namedCfg := FieldPath(`ByNamed["k"].Code`, By(func(v interface{}) error {
			got = v.(string)
			return nil
		}))
		// Build a root with a named-key map field via an anonymous local shape.
		root := struct {
			ByNamed map[fpKey]fpRow `json:"by_named"`
		}{ByNamed: named}
		assert.NoError(t, ValidateStruct(&root, namedCfg))
		assert.Equal(t, "named", got)

		// A missing named key is still an InternalError.
		err := ValidateStruct(&root, FieldPath(`ByNamed["absent"].Code`, Required))
		fpAssertInternal(t, err)
	})

	t.Run("nil intermediate pointers and nil elements yield no leaves", func(t *testing.T) {
		form := &fpForm{
			Rows: []fpRow{
				{Code: "with-home", Home: &fpAddr{Street: "s"}},
				{Code: "nil-home", Home: nil},
			},
			PtrRows: []*fpRow{{Code: "p0"}, nil, {Code: "p2"}},
			NullRow: nil,
			Node:    &fpNode{Name: "root", Next: nil},
		}

		homeCalls := 0
		assert.NoError(t, ValidateStruct(form, FieldPath("Rows[*].Home.Street", fpCountRule(&homeCalls))))
		assert.Equal(t, 1, homeCalls, "only the non-nil Home pointer produces a leaf")

		ptrCalls := 0
		var ptrValues []string
		ptrCfg := FieldPath("PtrRows[*].Code", By(func(v interface{}) error {
			ptrCalls++
			ptrValues = append(ptrValues, v.(string))
			return nil
		}))
		assert.NoError(t, ValidateStruct(form, ptrCfg))
		assert.Equal(t, 2, ptrCalls)
		assert.Equal(t, []string{"p0", "p2"}, ptrValues)

		nullRowCalls := 0
		assert.NoError(t, ValidateStruct(form, FieldPath("NullRow.Code", fpCountRule(&nullRowCalls))))
		assert.Equal(t, 0, nullRowCalls)

		nodeCalls := 0
		assert.NoError(t, ValidateStruct(form, FieldPath("Node.Next.Name", fpCountRule(&nodeCalls))))
		assert.Equal(t, 0, nodeCalls)

		form.Node.Next = &fpNode{Name: "deep"}
		var deep string
		assert.NoError(t, ValidateStruct(form, FieldPath("Node.Next.Name", By(func(v interface{}) error {
			deep = v.(string)
			return nil
		}))))
		assert.Equal(t, "deep", deep)
	})

	t.Run("empty wildcard produces no leaves", func(t *testing.T) {
		form := &fpForm{}
		rowsCalls, mapCalls := 0, 0
		assert.NoError(t, ValidateStruct(form, FieldPath("Rows[*].Code", fpCountRule(&rowsCalls))))
		assert.Equal(t, 0, rowsCalls)
		assert.NoError(t, ValidateStruct(form, FieldPath("ByCode[*].Code", fpCountRule(&mapCalls))))
		assert.Equal(t, 0, mapCalls)
	})

	t.Run("nil root pointer stays valid", func(t *testing.T) {
		var nilForm *fpForm
		assert.NoError(t, ValidateStruct(nilForm, FieldPath("Rows[*].Code", Required)))
		assert.NoError(t, ValidateStructWithContext(context.Background(), (*fpForm)(nil), FieldPath("Rows[*].Code", Required)))
	})

	t.Run("anonymous embedded fields must be named explicitly", func(t *testing.T) {
		form := &fpForm{
			FpEmbed:    FpEmbed{Inside: "inside-value"},
			FpEmbedPtr: &FpEmbedPtr{Deep: "deep-value"},
		}
		var inside, deep string
		assert.NoError(t, ValidateStruct(form, FieldPath("FpEmbed.Inside", By(func(v interface{}) error {
			inside = v.(string)
			return nil
		}))))
		assert.Equal(t, "inside-value", inside)
		assert.NoError(t, ValidateStruct(form, FieldPath("FpEmbedPtr.Deep", By(func(v interface{}) error {
			deep = v.(string)
			return nil
		}))))
		assert.Equal(t, "deep-value", deep)

		for _, selector := range []string{"Inside", "Deep", "FpEmbed.Missing"} {
			err := ValidateStruct(form, FieldPath(selector, Required))
			fpAssertInternal(t, err)
		}
	})

	t.Run("rules keep short-circuit and Skip semantics", func(t *testing.T) {
		form := &fpForm{Rows: []fpRow{{Code: ""}}}

		secondRuleCalls := 0
		err := ValidateStruct(form, FieldPath("Rows[*].Code", Required, fpCountRule(&secondRuleCalls)))
		assert.Error(t, err)
		assert.Equal(t, 0, secondRuleCalls, "the failing Required short-circuits later rules")

		assert.NoError(t, ValidateStruct(form, FieldPath("Rows[*].Code", Skip, Required)))
		assert.NoError(t, ValidateStruct(form, FieldPath("Rows[*].Code", Skip.When(true), Required)))
		err = ValidateStruct(form, FieldPath("Rows[*].Code", Skip.When(false), Required))
		assert.Error(t, err)
	})

	t.Run("syntax errors are InternalError", func(t *testing.T) {
		form := &fpForm{Rows: []fpRow{{Code: "x"}}}
		badSelectors := []string{
			"",
			".Rows",
			"Rows.",
			"Rows..Code",
			"Rows[",
			"Rows]",
			"Rows[abc]",
			"Rows[-1]",
			"Rows[*",
			"Rows[0",
			`Rows["k]`,
			`Rows["k"x]`,
			"Rows[1.0]",
			"Rows[ 0]",
			"Rows[0][]",
			"Rows[999999999999999999999999999999]",
		}
		for _, selector := range badSelectors {
			err := ValidateStruct(form, FieldPath(selector, Required))
			ie := fpAssertInternal(t, err)
			assert.NotEmpty(t, ie.InternalError().Error(), selector)
		}
	})

	t.Run("resolution failures are InternalError", func(t *testing.T) {
		form := &fpForm{
			Rows:   []fpRow{{Code: "x"}},
			ByCode: map[string]fpRow{"k": {}},
			Tags:   map[string][]string{"t": {"a"}},
			Title:  "hi",
			Dots:   map[string]string{},
		}
		badSelectors := []string{
			"Rows[9].Code",           // explicit index out of range
			"Rows[*].Missing",        // field does not exist
			"Rows[*].secret",         // unexported field
			`ByCode["missing"].Code`, // explicit map key absent
			"Rows.Code",              // field on a slice: type mismatch
			"Rows[0].Code[0]",        // bracket on a string: type mismatch
			`Tags["t"][9]`,           // nested index out of range
			"Title[0]",               // bracket on a string field
			`Dots["absent"]`,         // explicit map key absent (string leaf)
		}
		for _, selector := range badSelectors {
			err := ValidateStruct(form, FieldPath(selector, Required))
			fpAssertInternal(t, err)
		}
	})

	t.Run("overlapping selectors conflict on the same concrete leaf", func(t *testing.T) {
		form := &fpForm{
			Rows:   []fpRow{{Code: "a"}, {Code: "b"}},
			ByCode: map[string]fpRow{"k": {Code: "c"}},
		}

		cases := [][2]string{
			{"Rows[*].Code", "Rows[0].Code"}, // wildcard vs explicit overlap
			{"Rows[*]", "Rows[1]"},           // wildcard elements vs explicit element
			{`ByCode[*].Code`, `ByCode["k"].Code`},
			{"Rows[0].Code", "Rows[0].Code"}, // identical selectors in one batch
		}
		for _, pair := range cases {
			calls := 0
			err := ValidateStructWithContext(context.Background(), form,
				FieldPath(pair[0], fpCountRule(&calls)),
				FieldPath(pair[1], fpCountRule(&calls)),
			)
			fpAssertInternal(t, err)
			assert.Equal(t, 0, calls, "conflict must be detected before any rule runs")
		}
	})

	t.Run("whole batch resolves before any user callback", func(t *testing.T) {
		form := &fpForm{Rows: []fpRow{{Code: "a"}}}
		goodCalls := 0
		good := FieldPath("Rows[*].Code", fpCountRule(&goodCalls))
		badPath := FieldPath("Rows[*].Unknown", Required)

		err := ValidateStructWithContext(context.Background(), form, good, badPath)
		fpAssertInternal(t, err)
		assert.Equal(t, 0, goodCalls)

		goodCalls = 0
		err = ValidateStruct(form, badPath, good)
		fpAssertInternal(t, err)
		assert.Equal(t, 0, goodCalls, "a later good selector must not run before an earlier bad one")

		// A bad pointer-based Field entry in the same batch is pre-resolved too.
		legacyBadPointer := Field(form.Title) // a string, not a pointer to a field
		goodCalls = 0
		err = ValidateStruct(form, good, legacyBadPointer)
		fpAssertInternal(t, err)
		assert.Equal(t, 0, goodCalls)

		// A legacy Field pointing at the root value is not a field pointer.
		legacyNotFound := Field(form)
		goodCalls = 0
		err = ValidateStruct(form, good, legacyNotFound)
		fpAssertInternal(t, err)
		assert.Equal(t, 0, goodCalls)
	})

	t.Run("one configuration serves two different roots and repeated calls", func(t *testing.T) {
		calls := int32(0)
		cfg := FieldPath("Rows[*].Code", By(func(interface{}) error {
			atomic.AddInt32(&calls, 1)
			return nil
		}))
		first := &fpForm{Rows: []fpRow{{Code: ""}, {Code: "ok"}}}
		second := &fpForm{Rows: []fpRow{{Code: "ok"}}}

		assert.NoError(t, ValidateStructWithContext(context.Background(), second, cfg))
		assert.Equal(t, int32(1), atomic.LoadInt32(&calls))

		// The counting rule itself always passes; the point here is that the
		// shared config re-expands both leaves of the other root.
		assert.NoError(t, ValidateStruct(first, cfg))
		assert.Equal(t, int32(3), atomic.LoadInt32(&calls))

		// Reusing the plan on the first root again re-expands its two leaves.
		assert.NoError(t, ValidateStruct(first, cfg))
		assert.Equal(t, int32(5), atomic.LoadInt32(&calls))
		assert.NoError(t, ValidateStructWithContext(context.Background(), second, cfg))
		assert.Equal(t, int32(6), atomic.LoadInt32(&calls))
	})
}

// TestFieldPathContexts covers FieldLocation propagation: Root/Parent/Path
// shapes, typed path entries, per-leaf slice ownership, context value and
// cancellation preservation, and the parent-row conditional rule pattern.
func TestFieldPathContexts(t *testing.T) {
	t.Run("location shape and typed path entries", func(t *testing.T) {
		type record struct {
			value  interface{}
			root   interface{}
			parent interface{}
			path   []interface{}
			ctxVal interface{}
			done   <-chan struct{}
		}
		var records []record

		parentCtx, cancel := context.WithCancel(context.WithValue(context.Background(), fpCtxKey{}, "keep-me"))
		defer cancel()
		parentDone := parentCtx.Done()

		cfg := FieldPath("Rows[*].Code", WithContext(func(ctx context.Context, value interface{}) error {
			loc, ok := LocationFromContext(ctx)
			if !assert.True(t, ok) {
				return nil
			}
			records = append(records, record{
				value:  value,
				root:   loc.Root,
				parent: loc.Parent,
				path:   append([]interface{}{}, loc.Path...),
				ctxVal: ctx.Value(fpCtxKey{}),
				done:   ctx.Done(),
			})
			return nil
		}))

		form := &fpForm{Rows: []fpRow{{Code: "code-value", Must: true}, {Code: "other", Must: false}}}
		assert.NoError(t, ValidateStructWithContext(parentCtx, form, cfg))

		if assert.Len(t, records, 2) {
			wantValues := []string{"code-value", "other"}
			for i, rec := range records {
				assert.Equal(t, wantValues[i], rec.value)
				assert.Equal(t, form, rec.root)
				assert.Equal(t, form.Rows[i], rec.parent)
				assert.Equal(t, []interface{}{"rows", i, "code"}, rec.path)
				assert.IsType(t, 0, rec.path[1], "array index must be an int")
				assert.IsType(t, "", rec.path[0], "field names must be strings")
				assert.Equal(t, "keep-me", rec.ctxVal, "parent context values are preserved")
				assert.Equal(t, parentDone, rec.done, "cancellation signal is preserved")
			}
		}
	})

	t.Run("LocationFromContext is absent without FieldPath", func(t *testing.T) {
		_, ok := LocationFromContext(context.Background())
		assert.False(t, ok)
		_, ok = LocationFromContext(nil)
		assert.False(t, ok)

		form := &fpForm{Title: "x"}
		assert.NoError(t, ValidateStruct(form, Field(&form.Title, WithContext(func(ctx context.Context, _ interface{}) error {
			_, ok := LocationFromContext(ctx)
			assert.False(t, ok)
			return nil
		}))))
	})

	t.Run("ValidateStruct entry still provides the location to WithContext rules", func(t *testing.T) {
		var seen bool
		cfg := FieldPath("Rows[*].Code", WithContext(func(ctx context.Context, _ interface{}) error {
			loc, ok := LocationFromContext(ctx)
			if ok {
				seen = true
				assert.Equal(t, []interface{}{"rows", 0, "code"}, loc.Path)
			}
			return nil
		}))
		form := &fpForm{Rows: []fpRow{{Code: "x"}}}
		assert.NoError(t, ValidateStruct(form, cfg))
		assert.True(t, seen)
	})

	t.Run("mutating returned Path cannot touch error tree or sibling leaves", func(t *testing.T) {
		var firstKeys []string
		cfg := FieldPath("Rows[*].Code", WithContext(func(ctx context.Context, value interface{}) error {
			loc, _ := LocationFromContext(ctx)
			firstKeys = append(firstKeys, loc.Path[0].(string))
			// The rule mutates its own Path copy, like the fixed consumer does.
			loc.Path[0] = "MUTATED"
			row := loc.Parent.(fpRow)
			if row.Must && value.(string) == "" {
				return errors.New("required by row")
			}
			return nil
		}))
		form := &fpForm{Rows: []fpRow{{Code: "", Must: true}, {Code: "", Must: false}}}
		err := ValidateStructWithContext(context.Background(), form, cfg)

		assert.Equal(t, []string{"rows", "rows"}, firstKeys, "sibling leaves keep their own path")
		assert.NotNil(t, fpLeafError(t, err, "rows", "0", "code"))
		assert.Nil(t, fpLeafError(t, err, "rows", "1", "code"))
		top := err.(Errors)
		assert.Contains(t, top, "rows")
		assert.NotContains(t, top, "MUTATED", "error tree must use the unmutated tag keys")
	})

	t.Run("parent row condition drives per-leaf validation and config reuse", func(t *testing.T) {
		calls := 0
		cfg := FieldPath("Rows[*].Code", WithContext(func(ctx context.Context, value interface{}) error {
			calls++
			loc, ok := LocationFromContext(ctx)
			if !assert.True(t, ok) {
				return nil
			}
			row := loc.Parent.(fpRow)
			if row.Must && value.(string) == "" {
				return errors.New("required by row")
			}
			return nil
		}))

		first := &fpForm{Rows: []fpRow{{Code: "", Must: true}, {Code: "", Must: false}}}
		err := ValidateStructWithContext(context.Background(), first, cfg)
		assert.NotNil(t, fpLeafError(t, err, "rows", "0", "code"))
		assert.Nil(t, fpLeafError(t, err, "rows", "1", "code"))
		assert.Equal(t, 2, calls)

		second := &fpForm{Rows: []fpRow{{Code: "ok", Must: true}}}
		assert.NoError(t, ValidateStructWithContext(context.Background(), second, cfg))
		assert.Equal(t, 3, calls, "the same config works on a different root")
	})

	t.Run("map key location entries are strings and parent is the map value", func(t *testing.T) {
		var gotPath []interface{}
		var gotParent interface{}
		cfg := FieldPath(`ByCode["a.b"].Code`, WithContext(func(ctx context.Context, _ interface{}) error {
			loc, _ := LocationFromContext(ctx)
			gotPath = append([]interface{}{}, loc.Path...)
			gotParent = loc.Parent
			return nil
		}))
		form := &fpForm{ByCode: map[string]fpRow{"a.b": {Code: "z"}}}
		assert.NoError(t, ValidateStruct(form, cfg))
		assert.Equal(t, []interface{}{"by_code", "a.b", "code"}, gotPath)
		assert.IsType(t, "", gotPath[1], "map keys are strings even when they contain dots")
		assert.Equal(t, fpRow{Code: "z"}, gotParent)
	})
}

// TestFieldPathErrors covers the nested validation.Errors tree shape, tag
// based keys, dotted map keys staying at one level, errors.Is/Flatten support
// and InternalError abort behavior.
func TestFieldPathErrors(t *testing.T) {
	t.Run("json tags build rows -> index -> email tree", func(t *testing.T) {
		form := &fpErrEmailForm{Rows: []fpErrEmailRow{{Email: ""}, {Email: "ok@example.com"}}}
		err := ValidateStruct(form, FieldPath("Rows[*].Email", Required))

		top, ok := err.(Errors)
		if !assert.True(t, ok) {
			t.Fatalf("expected Errors, got %T: %v", err, err)
		}
		rows, ok := top["rows"].(Errors)
		if !assert.True(t, ok) {
			t.Fatalf("expected nested Errors at rows: %v", top["rows"])
		}
		row0, ok := rows["0"].(Errors)
		if !assert.True(t, ok) {
			t.Fatalf("expected nested Errors at rows.0: %v", rows["0"])
		}
		assert.NotNil(t, row0["email"])
		assert.NotContains(t, rows, "1", "valid row contributes no error key")

		assert.True(t, errors.Is(err, ErrRequired), "Errors.Is reaches the nested Required error")

		flat := Flatten(err)
		if assert.Len(t, flat, 1) {
			assert.Equal(t, []string{"rows", "0", "email"}, flat[0].Path)
			assert.Equal(t, "rows.0.email", flat[0].Field())
			assert.Equal(t, "/rows/0/email", flat[0].Pointer())
			assert.Equal(t, "validation_required", flat[0].Code)
		}
	})

	t.Run("map dot key remains a single hierarchy level", func(t *testing.T) {
		form := &fpDotLimitForm{ByCode: map[string]fpDotLimitRow{`a.b`: {Limit: 0}, "plain": {Limit: 4}}}
		err := ValidateStruct(form, FieldPath(`ByCode["a.b"].Limit`, Required))

		leaf := fpLeafError(t, err, "by_code", "a.b", "limit")
		assert.NotNil(t, leaf)

		byCode := err.(Errors)["by_code"].(Errors)
		assert.Contains(t, byCode, "a.b")
		assert.NotContains(t, byCode, "a")

		flat := Flatten(err)
		if assert.Len(t, flat, 1) {
			assert.Equal(t, []string{"by_code", "a.b", "limit"}, flat[0].Path)
			assert.Equal(t, "/by_code/a.b/limit", flat[0].Pointer())
		}
	})

	t.Run("multiple failing rows use numeric index keys", func(t *testing.T) {
		form := &fpErrEmailForm{Rows: []fpErrEmailRow{{Email: "ok"}, {Email: ""}, {Email: "also-ok"}, {Email: ""}}}
		err := ValidateStruct(form, FieldPath("Rows[*].Email", Required))
		rows := err.(Errors)["rows"].(Errors)
		assert.Contains(t, rows, "1")
		assert.Contains(t, rows, "3")
		assert.NotContains(t, rows, "0")
		assert.NotContains(t, rows, "2")

		flat := Flatten(err)
		if assert.Len(t, flat, 2) {
			assert.Equal(t, []string{"rows", "1", "email"}, flat[0].Path)
			assert.Equal(t, []string{"rows", "3", "email"}, flat[1].Path)
		}
	})

	t.Run("successful validation returns nil", func(t *testing.T) {
		form := &fpErrEmailForm{Rows: []fpErrEmailRow{{Email: "a@b.c"}}}
		assert.NoError(t, ValidateStruct(form, FieldPath("Rows[*].Email", Required)))
		assert.NoError(t, ValidateStructWithContext(context.Background(), form, FieldPath("Rows[*].Email", Required)))
	})

	t.Run("rule InternalError aborts remaining leaves", func(t *testing.T) {
		calls := 0
		rule := By(func(interface{}) error {
			calls++
			if calls == 2 {
				return NewInternalError(errors.New("boom internal"))
			}
			return nil
		})
		form := &fpForm{Rows: []fpRow{{Code: "a"}, {Code: "b"}, {Code: "c"}}}
		err := ValidateStruct(form, FieldPath("Rows[*].Code", rule))

		ie := fpAssertInternal(t, err)
		assert.Equal(t, "boom internal", ie.InternalError().Error())
		assert.Equal(t, 2, calls, "the third leaf must not run after the InternalError")
	})

	t.Run("selector configuration errors are returned as InternalError not Errors", func(t *testing.T) {
		form := &fpForm{Rows: []fpRow{{Code: "a"}}}
		err := ValidateStruct(form, FieldPath("Rows[*].Missing", Required))
		fpAssertInternal(t, err)
		_, isErrors := err.(Errors)
		assert.False(t, isErrors)
	})
}

// TestFieldPathCompatibility checks the new entry point against the legacy
// Field pointer flow and the Each rule, mixed batches, context/non-context
// entry parity and concurrent reuse of one configuration.
func TestFieldPathCompatibility(t *testing.T) {
	t.Run("plain Field pointer entry keeps its original behavior", func(t *testing.T) {
		form := &fpForm{Title: ""}
		err := ValidateStruct(form, Field(&form.Title, Required))
		assert.EqualError(t, err, "title: cannot be blank.")

		form.Title = "now set"
		assert.NoError(t, ValidateStruct(form, Field(&form.Title, Required)))

		// Skip and a context rule through the legacy entry still work.
		assert.NoError(t, ValidateStructWithContext(context.Background(), form,
			Field(&form.Title, Skip, Required),
		))
		var legacyLocation bool
		assert.NoError(t, ValidateStructWithContext(context.Background(), form,
			Field(&form.Title, WithContext(func(ctx context.Context, _ interface{}) error {
				_, legacyLocation = LocationFromContext(ctx)
				return nil
			})),
		))
		assert.False(t, legacyLocation, "plain Field does not install a FieldLocation")
	})

	t.Run("Field and FieldPath coexist in one batch", func(t *testing.T) {
		form := &fpForm{Title: "", Rows: []fpRow{{Code: ""}}}
		err := ValidateStructWithContext(context.Background(), form,
			Field(&form.Title, Required),
			FieldPath("Rows[*].Code", Required),
		)
		top, ok := err.(Errors)
		if !assert.True(t, ok) {
			t.Fatalf("expected combined Errors, got %T: %v", err, err)
		}
		assert.NotNil(t, top["title"])
		assert.NotNil(t, fpLeafError(t, err, "rows", "0", "code"))
	})

	t.Run("FieldPath tree matches Field plus Each with per-row ValidateStruct", func(t *testing.T) {
		rows := []fpRow{{Code: ""}, {Code: "ok"}}

		pathForm := &fpForm{Rows: rows}
		pathErr := ValidateStruct(pathForm, FieldPath("Rows[*].Code", Required))

		eachForm := &fpForm{Rows: rows}
		eachErr := ValidateStruct(eachForm, Field(&eachForm.Rows, Each(By(func(value interface{}) error {
			row := value.(fpRow)
			return ValidateStruct(&row, Field(&row.Code, Required))
		}))))

		assert.Equal(t, pathErr.Error(), eachErr.Error(), "error tree text matches")

		pathFlat := Flatten(pathErr)
		eachFlat := Flatten(eachErr)
		if assert.Len(t, pathFlat, 1) && assert.Len(t, eachFlat, 1) {
			assert.Equal(t, eachFlat[0].Path, pathFlat[0].Path)
			assert.Equal(t, eachFlat[0].Code, pathFlat[0].Code)
		}
		assert.True(t, errors.Is(pathErr, ErrRequired))
		assert.True(t, errors.Is(eachErr, ErrRequired))
	})

	t.Run("Each composes as a rule of a container FieldPath", func(t *testing.T) {
		form := &fpForm{Rows: []fpRow{{Code: ""}, {Code: "ok"}}}
		err := ValidateStruct(form, FieldPath("Rows", Each(By(func(value interface{}) error {
			row := value.(fpRow)
			if row.Code == "" {
				return errors.New("code empty")
			}
			return nil
		}))))
		assert.EqualError(t, fpLeafError(t, err, "rows", "0"), "code empty")
		assert.Nil(t, fpLeafError(t, err, "rows", "1"))
	})

	t.Run("ValidateStruct and ValidateStructWithContext agree for plain rules", func(t *testing.T) {
		cfg := FieldPath("Rows[*].Code", Required)
		plain := &fpForm{Rows: []fpRow{{Code: ""}}}
		withCtx := &fpForm{Rows: []fpRow{{Code: ""}}}
		errPlain := ValidateStruct(plain, cfg)
		errCtx := ValidateStructWithContext(context.Background(), withCtx, cfg)
		assert.Equal(t, errPlain.Error(), errCtx.Error())
	})

	t.Run("configuration is reusable concurrently across roots", func(t *testing.T) {
		cfg := FieldPath("Rows[*].Code", Required)
		valid := &fpForm{Rows: []fpRow{{Code: "ok"}}}
		invalid := &fpForm{Rows: []fpRow{{Code: ""}, {Code: "ok"}}}

		var wg sync.WaitGroup
		var mismatches int64
		for i := 0; i < 32; i++ {
			wg.Add(1)
			go func(i int) {
				defer wg.Done()
				root := valid
				wantErr := false
				if i%2 == 0 {
					root = invalid
					wantErr = true
				}
				err := ValidateStructWithContext(context.Background(), root, cfg)
				if (err != nil) != wantErr {
					atomic.AddInt64(&mismatches, 1)
				}
				// The config must keep working after a configuration-error call
				// as well; here every call uses the valid selector.
			}(i)
		}
		wg.Wait()
		assert.Equal(t, int64(0), atomic.LoadInt64(&mismatches))
	})

	t.Run("config survives a failed resolution on another batch", func(t *testing.T) {
		cfg := FieldPath("Rows[*].Code", Required)
		form := &fpForm{Rows: []fpRow{{Code: "ok"}}}
		bad := FieldPath("Rows[*].Unknown", Required)

		fpAssertInternal(t, ValidateStruct(form, cfg, bad))
		assert.NoError(t, ValidateStruct(form, cfg), "the good config is still usable")
	})
}
