package validator

import (
	"context"
	"fmt"
	"reflect"
	"sync"
	"testing"

	. "github.com/go-playground/assert/v2"
	"github.com/go-playground/locales/en"
	ut "github.com/go-playground/universal-translator"
)

// countingValidator records every struct namespace a "counted" validation runs
// on, letting tests prove that unrelated branches never execute.
type countingValidator struct {
	mu    sync.Mutex
	runs  map[string]int
	total int64
}

func newCountingValidator() *countingValidator {
	return &countingValidator{runs: make(map[string]int)}
}

func (c *countingValidator) fn() Func {
	return func(fl FieldLevel) bool {
		vd := fl.(*validate)
		key := appendAltName(vd.curStructNs, vd.cf.name)

		c.mu.Lock()
		c.runs[key]++
		c.total++
		c.mu.Unlock()
		return true
	}
}

func (c *countingValidator) count(ns string) int {
	c.mu.Lock()
	defer c.mu.Unlock()
	return c.runs[ns]
}

func (c *countingValidator) namespaces() map[string]int {
	c.mu.Lock()
	defer c.mu.Unlock()
	out := make(map[string]int, len(c.runs))
	for k, v := range c.runs {
		out[k] = v
	}
	return out
}

func newIncrementalValidate(t *testing.T, counter *countingValidator) *Validate {
	t.Helper()
	v := New()
	// counted must run on nil pointers so tests can observe that a
	// pointer-became-nil branch was actually traversed.
	Equal(t, v.RegisterValidation("counted", counter.fn(), true), nil)
	return v
}

// errorKey identifies a single field error by namespace and tag, the two
// dimensions incremental selection can influence.
type errorKey struct {
	ns  string
	tag string
}

func errorKeys(err error) map[errorKey]FieldError {
	out := make(map[errorKey]FieldError)
	if err == nil {
		return out
	}
	for _, fe := range err.(ValidationErrors) {
		out[errorKey{ns: fe.StructNamespace(), tag: fe.Tag()}] = fe
	}
	return out
}

// assertParity checks that every error produced incrementally is identical to
// the full validation's error for the same namespace and tag, and that the
// full validation produces no additional error for any namespace the
// incremental run actually visited.
func assertParity(t *testing.T, full, inc error, visited map[string]int) {
	t.Helper()

	fullErrs := errorKeys(full)
	incErrs := errorKeys(inc)

	for key, incFE := range incErrs {
		fullFE, ok := fullErrs[key]
		EqualSkip(t, 1, ok, true)
		EqualSkip(t, 1, fullFE.Namespace(), incFE.Namespace())
		EqualSkip(t, 1, fullFE.StructNamespace(), incFE.StructNamespace())
		EqualSkip(t, 1, fullFE.Field(), incFE.Field())
		EqualSkip(t, 1, fullFE.StructField(), incFE.StructField())
		EqualSkip(t, 1, fullFE.Tag(), incFE.Tag())
		EqualSkip(t, 1, fullFE.ActualTag(), incFE.ActualTag())
		EqualSkip(t, 1, fullFE.Param(), incFE.Param())
	}

	for key := range fullErrs {
		if _, touched := visited[key.ns]; !touched {
			continue
		}
		_, ok := incErrs[key]
		EqualSkip(t, 1, ok, true)
	}
}

// incOrder covers the headline Start/End cross-field case plus an unrelated
// branch.
type incOrder struct {
	Start int `validate:"counted,gte=0"`
	End   int `validate:"counted,gtefield=Start"`
	Other int `validate:"counted,gte=0"`
}

func TestStructIncrementalCrossFieldAndParity(t *testing.T) {
	counter := newCountingValidator()
	validate := newIncrementalValidate(t, counter)

	order := incOrder{Start: 5, End: 1, Other: -1}

	// Full validation as the control.
	fullErr := validate.Struct(order)
	NotEqual(t, fullErr, nil)
	Equal(t, counter.count("incOrder.Start"), 1)
	Equal(t, counter.count("incOrder.End"), 1)
	Equal(t, counter.count("incOrder.Other"), 1)

	// Changing Start must re-check Start itself and End (gtefield=Start), but
	// must not touch the unrelated Other branch.
	counter.runs = make(map[string]int)
	incErr := validate.StructIncremental(order, "Start")

	Equal(t, counter.count("incOrder.Start"), 1)
	Equal(t, counter.count("incOrder.End"), 1)
	Equal(t, counter.count("incOrder.Other"), 0)

	AssertError(t, incErr, "incOrder.End", "incOrder.End", "End", "End", "gtefield")
	assertParity(t, fullErr, incErr, counter.namespaces())

	// A valid object produces no errors incrementally either.
	valid := incOrder{Start: 1, End: 2, Other: 3}
	Equal(t, validate.StructIncremental(valid, "Start"), nil)

	// Changing End only re-runs End; Start has no dependency on it.
	counter.runs = make(map[string]int)
	_ = validate.StructIncremental(order, "End")
	Equal(t, counter.count("incOrder.Start"), 0)
	Equal(t, counter.count("incOrder.End"), 1)
	Equal(t, counter.count("incOrder.Other"), 0)
}

func TestStructIncrementalChainedConstraintsAndCycle(t *testing.T) {
	type chain struct {
		A int `validate:"counted"`
		B int `validate:"counted,gtefield=A"`
		C int `validate:"counted,gtefield=B"`
	}

	type cyclic struct {
		D int `validate:"counted,gtefield=E"`
		E int `validate:"counted,gtefield=D"`
	}

	counter := newCountingValidator()
	validate := newIncrementalValidate(t, counter)

	c := chain{A: 1, B: 0, C: 0}
	_ = validate.StructIncremental(c, "A")
	Equal(t, counter.count("chain.A"), 1)
	Equal(t, counter.count("chain.B"), 1)
	Equal(t, counter.count("chain.C"), 1)

	counter.runs = make(map[string]int)
	cy := cyclic{D: 1, E: 2}
	_ = validate.StructIncremental(cy, "D")
	// A cycle converges: both fields run exactly once.
	Equal(t, counter.count("cyclic.D"), 1)
	Equal(t, counter.count("cyclic.E"), 1)
}

type incInner struct {
	B int `validate:"counted"`
	C int `validate:"counted,gtefield=B"`
}

type incOuter struct {
	X     int `validate:"counted,gtefield=Inner.B"`
	Inner *incInner
	Plain int `validate:"counted,gte=0"`
}

func TestStructIncrementalNestedAndCrossLevel(t *testing.T) {
	counter := newCountingValidator()
	validate := newIncrementalValidate(t, counter)

	outer := incOuter{
		X:     10,
		Inner: &incInner{B: 5, C: 1},
		Plain: 1,
	}

	fullErr := validate.Struct(outer)

	counter.runs = make(map[string]int)
	incErr := validate.StructIncremental(outer, "Inner.B")

	// Inner.B, its dependent Inner.C and the outer X (which compares against
	// Inner.B) all re-run; Plain does not.
	Equal(t, counter.count("incOuter.Inner.B"), 1)
	Equal(t, counter.count("incOuter.Inner.C"), 1)
	Equal(t, counter.count("incOuter.X"), 1)
	Equal(t, counter.count("incOuter.Plain"), 0)
	Equal(t, counter.count("incOuter.Inner"), 0)

	assertParity(t, fullErr, incErr, counter.namespaces())

	// Changing the whole Inner subtree forces every inner field and the outer
	// dependent, but still leaves Plain alone.
	counter.runs = make(map[string]int)
	_ = validate.StructIncremental(outer, "Inner")
	Equal(t, counter.count("incOuter.Inner.B"), 1)
	Equal(t, counter.count("incOuter.Inner.C"), 1)
	Equal(t, counter.count("incOuter.X"), 1)
	Equal(t, counter.count("incOuter.Plain"), 0)
}

func TestStructIncrementalPointerBecomesNil(t *testing.T) {
	type nilable struct {
		Ptr   *int `validate:"counted,required"`
		Other int  `validate:"counted,gte=0"`
	}

	counter := newCountingValidator()
	validate := newIncrementalValidate(t, counter)

	v := 0
	s := nilable{Ptr: &v, Other: 1}
	Equal(t, validate.Struct(s), nil)

	s.Ptr = nil
	fullErr := validate.Struct(s)
	counter.runs = make(map[string]int)
	incErr := validate.StructIncremental(s, "Ptr")

	AssertError(t, incErr, "nilable.Ptr", "nilable.Ptr", "Ptr", "Ptr", "required")
	Equal(t, counter.count("nilable.Ptr"), 1)
	Equal(t, counter.count("nilable.Other"), 0)
	assertParity(t, fullErr, incErr, counter.namespaces())

	// Nested pointer turning nil must stay consistent with full validation,
	// including the outer field that references through it.
	outer := incOuter{X: 1, Inner: nil, Plain: 1}
	fullErr = validate.Struct(outer)
	counter.runs = make(map[string]int)
	incErr = validate.StructIncremental(outer, "Inner")
	assertParity(t, fullErr, incErr, counter.namespaces())
	AssertError(t, incErr, "incOuter.X", "incOuter.X", "X", "X", "gtefield")
}

type incCSInner struct {
	CreatedAt int
}

type incCSOuter struct {
	Inner     *incCSInner
	CreatedAt int `validate:"counted,eqcsfield=Inner.CreatedAt"`
	Other     int `validate:"counted"`
}

func TestStructIncrementalCrossStructField(t *testing.T) {
	counter := newCountingValidator()
	validate := newIncrementalValidate(t, counter)

	s := incCSOuter{
		Inner:     &incCSInner{CreatedAt: 1},
		CreatedAt: 1,
	}
	Equal(t, validate.Struct(s), nil)

	s.Inner.CreatedAt = 2
	fullErr := validate.Struct(s)
	counter.runs = make(map[string]int)
	incErr := validate.StructIncremental(s, "Inner.CreatedAt")

	Equal(t, counter.count("incCSOuter.CreatedAt"), 1)
	Equal(t, counter.count("incCSOuter.Other"), 0)
	AssertError(t, incErr, "incCSOuter.CreatedAt", "incCSOuter.CreatedAt", "CreatedAt", "CreatedAt", "eqcsfield")
	assertParity(t, fullErr, incErr, counter.namespaces())
}

type incLine struct {
	Min int `validate:"counted"`
	Max int `validate:"counted,gtefield=Min"`
}

type incDoc struct {
	Lines []*incLine `validate:"counted,dive"`
	Total int        `validate:"counted,gte=0"`
}

func TestStructIncrementalSliceDiveAndDeleteShift(t *testing.T) {
	counter := newCountingValidator()
	validate := newIncrementalValidate(t, counter)

	doc := incDoc{
		Lines: []*incLine{
			{Min: 1, Max: 2},
			{Min: 3, Max: 4},
			{Min: 5, Max: 6},
		},
		Total: 1,
	}
	Equal(t, validate.Struct(doc), nil)

	// An in-place edit of one element touches only that element, including its
	// internally dependent field, without shifting siblings.
	counter.runs = make(map[string]int)
	_ = validate.StructIncremental(doc, "Lines[0].Min")
	Equal(t, counter.count("incDoc.Lines[0].Min"), 1)
	Equal(t, counter.count("incDoc.Lines[0].Max"), 1)
	Equal(t, counter.count("incDoc.Lines[1].Min"), 0)
	Equal(t, counter.count("incDoc.Lines[2].Min"), 0)
	Equal(t, counter.count("incDoc.Total"), 0)

	// Deleting Lines[1] shifts elements 1 and 2: the surviving element 1
	// re-runs, element 0 does not, and Total stays untouched.
	doc.Lines = append(doc.Lines[:1], doc.Lines[2:]...)
	counter.runs = make(map[string]int)
	_ = validate.StructIncremental(doc, "Lines[1]")
	Equal(t, counter.count("incDoc.Lines[0].Min"), 0)
	Equal(t, counter.count("incDoc.Lines[0].Max"), 0)
	Equal(t, counter.count("incDoc.Lines[1].Min"), 1)
	Equal(t, counter.count("incDoc.Lines[1].Max"), 1)
	// The old index 2 no longer exists after the delete.
	Equal(t, counter.count("incDoc.Lines[2].Min"), 0)
	Equal(t, counter.count("incDoc.Total"), 0)

	// Changing the slice as a whole re-validates every remaining element.
	counter.runs = make(map[string]int)
	_ = validate.StructIncremental(doc, "Lines")
	Equal(t, counter.count("incDoc.Lines[0].Min"), 1)
	Equal(t, counter.count("incDoc.Lines[1].Min"), 1)
	Equal(t, counter.count("incDoc.Total"), 0)

	// Full validation parity on an invalid document, including error
	// namespaces after the shift.
	doc.Lines[1].Max = 0 // Max < Min now
	fullErr := validate.Struct(doc)
	counter.runs = make(map[string]int)
	incErr := validate.StructIncremental(doc, "Lines[1].Min")
	AssertError(t, incErr, "incDoc.Lines[1].Max", "incDoc.Lines[1].Max", "Max", "Max", "gtefield")
	assertParity(t, fullErr, incErr, counter.namespaces())
}

func TestStructIncrementalMapDive(t *testing.T) {
	type item struct {
		Value int `validate:"counted,gte=0"`
	}
	type holder struct {
		Items map[string]*item `validate:"counted,dive"`
		Other int              `validate:"counted"`
	}

	counter := newCountingValidator()
	validate := newIncrementalValidate(t, counter)

	h := holder{
		Items: map[string]*item{
			"a": {Value: 1},
			"b": {Value: 2},
		},
	}
	Equal(t, validate.Struct(h), nil)

	counter.runs = make(map[string]int)
	_ = validate.StructIncremental(h, "Items[a]")
	Equal(t, counter.count("holder.Items[a].Value"), 1)
	Equal(t, counter.count("holder.Items[b].Value"), 0)
	Equal(t, counter.count("holder.Other"), 0)

	h.Items["a"].Value = -1
	fullErr := validate.Struct(h)
	counter.runs = make(map[string]int)
	incErr := validate.StructIncremental(h, "Items[a].Value")
	AssertError(t, incErr, "holder.Items[a].Value", "holder.Items[a].Value", "Value", "Value", "gte")
	assertParity(t, fullErr, incErr, counter.namespaces())
}

// incStructLevel is exercised by both the conservative and the explicit
// dependency struct-level callbacks.
type incStructLevel struct {
	Start int
	End   int
	Plain int
}

func TestStructIncrementalStructLevelCallbacks(t *testing.T) {
	validate := New()

	calls := 0
	validate.RegisterStructValidation(func(sl StructLevel) {
		calls++
		st := sl.Current().Interface().(incStructLevel)
		if st.End < st.Start {
			sl.ReportError(st.End, "End", "End", "structlevel_range", "")
		}
	}, incStructLevel{})

	s := incStructLevel{Start: 5, End: 1, Plain: 0}
	fullErr := validate.Struct(s)

	// Without declared dependencies any in-struct change re-runs the callback.
	calls = 0
	incErr := validate.StructIncremental(s, "Plain")
	Equal(t, calls, 1)
	assertParity(t, fullErr, incErr, map[string]int{"incStructLevel.Plain": 1, "incStructLevel.End": 1})

	// Declaring the real dependencies narrows the callback down to changes on
	// Start or End only.
	Equal(t, validate.RegisterStructValidationDependencies(incStructLevel{}, "Start", "End"), nil)

	calls = 0
	_ = validate.StructIncremental(s, "Plain")
	Equal(t, calls, 0)

	calls = 0
	incErr = validate.StructIncremental(s, "Start")
	Equal(t, calls, 1)
	AssertError(t, incErr, "incStructLevel.End", "incStructLevel.End", "End", "End", "structlevel_range")
	assertParity(t, fullErr, incErr, map[string]int{"incStructLevel.Start": 1, "incStructLevel.End": 1})
}

func TestStructIncrementalStructLevelDepsAfterCacheWarm(t *testing.T) {
	validate := New()
	calls := 0
	validate.RegisterStructValidation(func(sl StructLevel) {
		calls++
	}, incStructLevel{})

	s := incStructLevel{}

	// Warm the struct cache before dependencies are registered.
	_ = validate.Struct(s)
	Equal(t, validate.RegisterStructValidationDependencies(incStructLevel{}, "Start"), nil)

	calls = 0
	_ = validate.StructIncremental(s, "End")
	Equal(t, calls, 0)

	calls = 0
	_ = validate.StructIncremental(s, "Start")
	Equal(t, calls, 1)
}

func TestStructIncrementalInvalidPathsAndInputs(t *testing.T) {
	validate := New()
	s := incOrder{}

	cases := []string{
		"",
		"Nope",
		"Start.Nope",
		"Lines[1]",
		"Start[1]",
		"Start.",
		"Start[",
	}

	for _, path := range cases {
		err := validate.StructIncremental(s, path)
		NotEqual(t, err, nil)
		_, ok := err.(*InvalidFieldPathError)
		Equal(t, ok, true)
	}

	// No paths at all.
	err := validate.StructIncremental(s)
	_, ok := err.(*InvalidFieldPathError)
	Equal(t, ok, true)

	// Non-struct inputs keep the standard InvalidValidationError.
	_, ok = validate.StructIncremental(1, "Start").(*InvalidValidationError)
	Equal(t, ok, true)

	// Dependency registration rejects non-structs and empty dependency lists.
	NotEqual(t, validate.RegisterStructValidationDependencies(1, "Start"), nil)
	NotEqual(t, validate.RegisterStructValidationDependencies(incOrder{}), nil)
}

func TestStructIncrementalAliasAndTranslationParity(t *testing.T) {
	validate := New()
	validate.RegisterAlias("inc_alias", "gte=0")

	type aliased struct {
		Value int `validate:"counted,inc_alias"`
		Other int `validate:"counted"`
	}

	enLocale := en.New()
	uni := ut.New(enLocale, enLocale)
	trans, _ := uni.GetTranslator("en")
	Equal(t, validate.RegisterTranslation("gte", trans,
		func(ut ut.Translator) error { return ut.Add("gte", "{0} must be >= {1}", false) },
		func(ut ut.Translator, fe FieldError) string {
			msg, _ := ut.T("gte", fe.Field(), fe.Param())
			return msg
		},
	), nil)

	counter := newCountingValidator()
	Equal(t, validate.RegisterValidation("counted", counter.fn()), nil)

	s := aliased{Value: -1}
	fullErr := validate.Struct(s)

	counter.runs = make(map[string]int)
	incErr := validate.StructIncremental(s, "Value")

	incFE := getError(incErr, "aliased.Value", "aliased.Value")
	NotEqual(t, incFE, nil)
	Equal(t, incFE.Tag(), "inc_alias")
	Equal(t, incFE.ActualTag(), "gte")

	fullFE := getError(fullErr, "aliased.Value", "aliased.Value")
	Equal(t, incFE.Error(), fullFE.Error())
	Equal(t, incFE.Translate(trans), fullFE.Translate(trans))
	Equal(t, incFE.Translate(trans), "Value must be >= 0")
	Equal(t, counter.count("aliased.Other"), 0)
}

func TestStructIncrementalTagNameFuncNamespaces(t *testing.T) {
	type named struct {
		Value int `json:"value_json" validate:"counted,gte=0"`
		Other int `json:"other_json" validate:"counted"`
	}

	counter := newCountingValidator()
	validate := newIncrementalValidate(t, counter)
	validate.RegisterTagNameFunc(func(fld reflect.StructField) string {
		name := fld.Tag.Get("json")
		if name == "-" {
			return ""
		}
		return name
	})

	s := named{Value: -1}
	fullErr := validate.Struct(s)

	counter.runs = make(map[string]int)
	incErr := validate.StructIncremental(s, "Value")

	// The alt namespace carries the JSON name while the struct namespace keeps
	// the Go field name, exactly as in a full validation.
	incFE := getError(incErr, "named.value_json", "named.Value")
	NotEqual(t, incFE, nil)
	Equal(t, incFE.Field(), "value_json")
	Equal(t, incFE.StructField(), "Value")

	fullFE := getError(fullErr, "named.value_json", "named.Value")
	Equal(t, incFE.Namespace(), fullFE.Namespace())
	Equal(t, incFE.StructNamespace(), fullFE.StructNamespace())
	Equal(t, counter.count("named.Other"), 0)
}

func TestStructIncrementalConcurrentSharedValidate(t *testing.T) {
	counter := newCountingValidator()
	validate := newIncrementalValidate(t, counter)

	doc := incDoc{
		Lines: []*incLine{
			{Min: 1, Max: 2},
			{Min: 3, Max: 4},
		},
		Total: 1,
	}

	const goroutines = 32
	const iterations = 50

	var wg sync.WaitGroup
	errs := make(chan error, goroutines)

	for g := 0; g < goroutines; g++ {
		wg.Add(1)
		go func(seed int) {
			defer wg.Done()
			for i := 0; i < iterations; i++ {
				switch (seed + i) % 3 {
				case 0:
					if err := validate.Struct(doc); err != nil {
						errs <- err
						return
					}
				case 1:
					if err := validate.StructIncremental(doc, "Lines[0].Min"); err != nil {
						errs <- err
						return
					}
				default:
					if err := validate.StructIncrementalCtx(context.Background(), doc, "Total"); err != nil {
						errs <- err
						return
					}
				}
			}
		}(g)
	}

	wg.Wait()
	close(errs)
	for err := range errs {
		t.Fatalf("concurrent validation failed: %v", err)
	}
}

func TestStructIncrementalFullSuiteParity(t *testing.T) {
	type deep struct {
		A int `validate:"counted,gte=0"`
		B int `validate:"counted,gtefield=A"`
	}
	type root struct {
		Start int            `validate:"counted,gte=0"`
		End   int            `validate:"counted,gtefield=Start"`
		Deep  *deep          `validate:"counted"`
		Lines []deep         `validate:"counted,dive"`
		Map   map[string]int `validate:"counted,dive,gte=0"`
	}

	counter := newCountingValidator()
	validate := newIncrementalValidate(t, counter)

	s := root{
		Start: 9,
		End:   1,                                  // gtefield fails
		Deep:  &deep{A: 5, B: 1},                  // gtefield fails
		Lines: []deep{{A: 1, B: 0}, {A: 4, B: 2}}, // both B fields fail
		Map:   map[string]int{"ok": 1, "bad": -1},
	}

	paths := []string{
		"Start",
		"End",
		"Deep",
		"Deep.A",
		"Deep.B",
		"Lines",
		"Lines[0]",
		"Lines[1].A",
		"Map[bad]",
	}

	fullErr := validate.Struct(s)

	for _, path := range paths {
		counter.runs = make(map[string]int)
		incErr := validate.StructIncremental(s, path)
		assertParity(t, fullErr, incErr, counter.namespaces())
	}
}

func TestStructIncrementalDoesNotChangeExistingEntryPoints(t *testing.T) {
	// StructPartial must keep its include semantics: it is not affected by the
	// incremental selection machinery.
	type partial struct {
		A int `validate:"counted,gte=0"`
		B int `validate:"counted,gtefield=A"`
	}

	counter := newCountingValidator()
	validate := newIncrementalValidate(t, counter)

	s := partial{A: -1, B: -1}
	err := validate.StructPartial(s, "A")
	NotEqual(t, err, nil)
	Equal(t, counter.count("partial.A"), 1)
	Equal(t, counter.count("partial.B"), 0)

	// And full Struct still runs everything.
	counter.runs = make(map[string]int)
	_ = validate.Struct(s)
	Equal(t, counter.count("partial.A"), 1)
	Equal(t, counter.count("partial.B"), 1)
}

func TestStructIncrementalErrorInterface(t *testing.T) {
	validate := New()
	err := validate.StructIncremental(incOrder{}, "Nope")
	NotEqual(t, err, nil)
	Equal(t, fmt.Sprintf("%T", err), "*validator.InvalidFieldPathError")
	Equal(t, err.Error() != "", true)
}

func TestStructIncrementalRequiredIfDependency(t *testing.T) {
	type conditional struct {
		Type  string `validate:"oneof=basic premium"`
		Code  string `validate:"required_if=Type premium"`
		Other string `validate:"counted"`
	}

	counter := newCountingValidator()
	validate := newIncrementalValidate(t, counter)

	s := conditional{Type: "basic", Code: "", Other: "x"}
	Equal(t, validate.Struct(s), nil)

	// Flipping Type to premium must re-check Code (required_if) but not Other.
	s.Type = "premium"
	fullErr := validate.Struct(s)
	counter.runs = make(map[string]int)
	incErr := validate.StructIncremental(s, "Type")

	AssertError(t, incErr, "conditional.Code", "conditional.Code", "Code", "Code", "required_if")
	Equal(t, counter.count("conditional.Other"), 0)
	assertParity(t, fullErr, incErr, counter.namespaces())
}

func TestStructIncrementalMultipleChangePathsMerge(t *testing.T) {
	counter := newCountingValidator()
	validate := newIncrementalValidate(t, counter)

	order := incOrder{Start: 5, End: 1, Other: -1}
	fullErr := validate.Struct(order)

	counter.runs = make(map[string]int)
	incErr := validate.StructIncremental(order, "Start", "Other")

	Equal(t, counter.count("incOrder.Start"), 1)
	Equal(t, counter.count("incOrder.End"), 1) // dependency of Start
	Equal(t, counter.count("incOrder.Other"), 1)
	assertParity(t, fullErr, incErr, counter.namespaces())
}

func TestStructIncrementalUnknownNestedPath(t *testing.T) {
	validate := New()
	s := incCSOuter{Inner: &incCSInner{}}

	for _, path := range []string{"Inner.Nope", "Inner.CreatedAt.Nope"} {
		err := validate.StructIncremental(s, path)
		_, ok := err.(*InvalidFieldPathError)
		Equal(t, ok, true)
	}
}

type incElemCheck struct {
	Kind int
	Code int
}

type incElemDoc struct {
	Items []incElemCheck `validate:"counted,dive"`
}

func TestStructIncrementalStructLevelWithinDiveElements(t *testing.T) {
	validate := New()
	calls := 0
	var mu sync.Mutex

	validate.RegisterStructValidation(func(sl StructLevel) {
		mu.Lock()
		calls++
		mu.Unlock()
		st := sl.Current().Interface().(incElemCheck)
		if st.Code < st.Kind {
			sl.ReportError(st.Code, "Code", "Code", "elem_range", "")
		}
	}, incElemCheck{})

	counter := newCountingValidator()
	Equal(t, validate.RegisterValidation("counted", counter.fn(), true), nil)

	doc := incElemDoc{
		Items: []incElemCheck{{Kind: 1, Code: 2}, {Kind: 3, Code: 4}, {Kind: 5, Code: 6}},
	}
	Equal(t, validate.Struct(doc), nil)

	// Editing element 0's field re-runs only element 0's struct level callback.
	mu.Lock()
	calls = 0
	mu.Unlock()
	_ = validate.StructIncremental(doc, "Items[0].Kind")
	mu.Lock()
	Equal(t, calls, 1)
	mu.Unlock()

	// Build a slice whose later element is invalid, then delete element 0.
	// Both surviving elements shift and their struct level callbacks run; the
	// invalid one reports under its post-shift namespace.
	doc = incElemDoc{
		Items: []incElemCheck{{Kind: 1, Code: 2}, {Kind: 5, Code: 6}, {Kind: 3, Code: 0}},
	}
	doc.Items = append(doc.Items[:0], doc.Items[1], doc.Items[2]) // delete original element 0
	mu.Lock()
	calls = 0
	mu.Unlock()
	incErr := validate.StructIncremental(doc, "Items[0]")
	mu.Lock()
	Equal(t, calls, 2) // both surviving elements are at indexes >= 0
	mu.Unlock()
	AssertError(t, incErr, "incElemDoc.Items[1].Code", "incElemDoc.Items[1].Code", "Code", "Code", "elem_range")
}

func TestStructIncrementalNestedDoubleDive(t *testing.T) {
	type cell struct {
		Value int `validate:"counted,gte=0"`
	}
	type grid struct {
		Rows [][]cell `validate:"counted,dive,dive"`
		Tag  int      `validate:"counted"`
	}

	counter := newCountingValidator()
	validate := newIncrementalValidate(t, counter)

	g := grid{
		Rows: [][]cell{{{Value: 1}, {Value: 2}}, {{Value: 3}, {Value: -1}}},
		Tag:  1,
	}
	fullErr := validate.Struct(g)

	counter.runs = make(map[string]int)
	incErr := validate.StructIncremental(g, "Rows[0][1].Value")

	Equal(t, counter.count("grid.Rows[0][1].Value"), 1)
	Equal(t, counter.count("grid.Rows[0][0].Value"), 0)
	Equal(t, counter.count("grid.Rows[1][0].Value"), 0)
	Equal(t, counter.count("grid.Rows[1][1].Value"), 0)
	Equal(t, counter.count("grid.Tag"), 0)
	assertParity(t, fullErr, incErr, counter.namespaces())

	// Deleting the first cell of a row shifts both remaining cells.
	g = grid{Rows: [][]cell{{{Value: 1}, {Value: 2}, {Value: 3}}}, Tag: 1}
	g.Rows[0] = append(g.Rows[0][:0], g.Rows[0][1], g.Rows[0][2])
	counter.runs = make(map[string]int)
	_ = validate.StructIncremental(g, "Rows[0][0]")
	Equal(t, counter.count("grid.Rows[0][0].Value"), 1)
	Equal(t, counter.count("grid.Rows[0][1].Value"), 1)
	Equal(t, counter.count("grid.Tag"), 0)
}

type incEmbeddedBase struct {
	BaseVal int `validate:"counted,gte=0"`
}

type incEmbeddedHolder struct {
	incEmbeddedBase
	Own int `validate:"counted,gte=0"`
}

func TestStructIncrementalEmbeddedStruct(t *testing.T) {
	counter := newCountingValidator()
	validate := newIncrementalValidate(t, counter)

	h := incEmbeddedHolder{incEmbeddedBase: incEmbeddedBase{BaseVal: -1}, Own: 1}
	fullErr := validate.Struct(h)

	counter.runs = make(map[string]int)
	incErr := validate.StructIncremental(h, "incEmbeddedBase.BaseVal")

	Equal(t, counter.count("incEmbeddedHolder.incEmbeddedBase.BaseVal"), 1)
	Equal(t, counter.count("incEmbeddedHolder.Own"), 0)
	assertParity(t, fullErr, incErr, counter.namespaces())

	// The promoted-style path without the embedding segment is rejected.
	_, ok := validate.StructIncremental(h, "BaseVal").(*InvalidFieldPathError)
	Equal(t, ok, true)
}

func TestStructIncrementalExplicitStructDepsWildcard(t *testing.T) {
	type line struct {
		Amount int
	}
	type doc struct {
		Lines []line
		Total int
	}

	validate := New()
	calls := 0
	validate.RegisterStructValidation(func(sl StructLevel) {
		calls++
	}, doc{})
	Equal(t, validate.RegisterStructValidationDependencies(doc{}, "Lines[0].Amount"), nil)

	d := doc{Lines: []line{{Amount: 1}, {Amount: 2}}, Total: 0}

	// A change on any element's Amount matches the wildcarded dependency.
	calls = 0
	_ = validate.StructIncremental(d, "Lines[1].Amount")
	Equal(t, calls, 1)

	// A change on Total does not.
	calls = 0
	_ = validate.StructIncremental(d, "Total")
	Equal(t, calls, 0)
}
