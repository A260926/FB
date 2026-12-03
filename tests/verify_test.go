/*
Copyright 2014 Google Inc. All rights reserved.

Licensed under the Apache License, Version 2.0 (the "License");
you may not use this file except in compliance with the License.
You may obtain a copy of the License at

    http://www.apache.org/licenses/LICENSE-2.0

Unless required by applicable law or agreed to in writing, software
distributed under the License is distributed on an "AS IS" BASIS,
WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
See the License for the specific language governing permissions and
limitations under the License.
*/

package fuzz_test

import (
	"reflect"
	"regexp"
	"strings"
	"testing"

	"github.com/google/gofuzz"
)

// Toy configuration made only of exported scalars, arrays and structs.
type displaySettings struct {
	Font   string
	Layout int
}

type auditSettings struct {
	Enabled bool
	Level   int
}

type toyConfig struct {
	Display displaySettings
	Audit   auditSettings
	Labels  [2]string
	Retries int
}

type innerSettings struct {
	Value int
}

type outerSettings struct {
	Inner innerSettings
	Name  string
}

type holderConfig struct {
	Outer outerSettings
}

// Types exercising the validation rules.
type withPointer struct {
	Okay  int
	Badly *int
}

type withSlice struct {
	Badly []string
}

type withMap struct {
	Badly map[string]int
}

type unexportedHolder struct {
	Okay      int
	secretVal int //nolint:unused
}

type arrayElement struct {
	Value int
}

type arrayHolder struct {
	Items [2]arrayElement
	Other int
}

var (
	typeDisplay     = reflect.TypeOf(&displaySettings{})
	typeAudit       = reflect.TypeOf(&auditSettings{})
	typeConfig      = reflect.TypeOf(&toyConfig{})
	typeInner       = reflect.TypeOf(&innerSettings{})
	typeHolder      = reflect.TypeOf(&holderConfig{})
	typeArrayHolder = reflect.TypeOf(&arrayHolder{})
)

func newCheckedFuzzer(t *testing.T) *fuzz.Fuzzer {
	t.Helper()
	return fuzz.NewWithSeed(41).NilChance(0)
}

// A well-behaved pair of generators: the config generator delegates Display to
// its own registered generator and otherwise only touches Retries.
func wellBehavedGenerators() (func(*toyConfig, fuzz.Continue), func(*displaySettings, fuzz.Continue)) {
	configGen := func(cfg *toyConfig, c fuzz.Continue) {
		c.Fuzz(&cfg.Display)
		cfg.Retries = 3
	}
	displayGen := func(d *displaySettings, _ fuzz.Continue) {
		d.Font = "fixed-font"
		d.Layout = 7
	}
	return configGen, displayGen
}

func wellBehavedPermissions() fuzz.FieldPermission {
	return fuzz.FieldPermission{
		typeConfig:  {"Display", "Retries"},
		typeDisplay: {"Font", "Layout"},
	}
}

func TestFuzzWithPermissionsAllowed(t *testing.T) {
	configGen, displayGen := wellBehavedGenerators()
	f := newCheckedFuzzer(t).Funcs(configGen, displayGen)

	var cfg toyConfig
	if err := f.FuzzWithPermissions(&cfg, wellBehavedPermissions()); err != nil {
		t.Fatalf("unexpected permission error: %v", err)
	}
	if cfg.Display.Font != "fixed-font" || cfg.Display.Layout != 7 {
		t.Fatalf("display generator did not run as expected: %+v", cfg.Display)
	}
	if cfg.Retries != 3 {
		t.Fatalf("config generator did not run as expected: %+v", cfg)
	}
	// Audit was never handed to a generator: it must keep its zero values.
	if cfg.Audit != (auditSettings{}) {
		t.Fatalf("audit settings were unexpectedly modified: %+v", cfg.Audit)
	}
}

func TestFuzzWithPermissionsRejectsNonStruct(t *testing.T) {
	f := newCheckedFuzzer(t)

	var n int
	if err := f.FuzzWithPermissions(&n, nil); err == nil {
		t.Fatal("expected an error for a pointer to a non-struct")
	}
	if err := f.FuzzWithPermissions(toyConfig{}, nil); err == nil {
		t.Fatal("expected an error for a non-pointer argument")
	}
	var nilCfg *toyConfig
	if err := f.FuzzWithPermissions(nilCfg, nil); err == nil {
		t.Fatal("expected an error for a nil pointer")
	}
}

func TestFuzzWithPermissionsRejectsUnsupportedFields(t *testing.T) {
	f := newCheckedFuzzer(t)

	cases := []struct {
		name string
		obj  interface{}
		bad  string
	}{
		{"pointer field", &withPointer{}, "Badly"},
		{"slice field", &withSlice{}, "Badly"},
		{"map field", &withMap{}, "Badly"},
		{"unexported field", &unexportedHolder{}, "secretVal"},
	}
	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			err := f.FuzzWithPermissions(tc.obj, nil)
			if err == nil {
				t.Fatalf("expected a validation error")
			}
			if !strings.Contains(err.Error(), tc.bad) {
				t.Fatalf("error %q does not identify field %q", err.Error(), tc.bad)
			}
		})
	}
}

func TestFuzzWithPermissionsRejectsBadPermissions(t *testing.T) {
	_, displayGen := wellBehavedGenerators()
	f := newCheckedFuzzer(t).Funcs(displayGen)

	// Path refers to a field that does not exist.
	err := f.FuzzWithPermissions(&toyConfig{}, fuzz.FieldPermission{
		typeDisplay: {"Font", "Nope"},
	})
	if err == nil || !strings.Contains(err.Error(), "Nope") {
		t.Fatalf("expected invalid path error mentioning Nope, got %v", err)
	}

	// Permission key without a registered generator.
	err = f.FuzzWithPermissions(&toyConfig{}, fuzz.FieldPermission{
		typeAudit: {"Enabled"},
	})
	if err == nil || !strings.Contains(err.Error(), typeAudit.String()) {
		t.Fatalf("expected unregistered generator error, got %v", err)
	}
}

func TestUnauthorizedChangeIsReportedAndTargetUntouched(t *testing.T) {
	const secretLayout = 12345
	// The display generator reaches beyond its declared fields by writing the
	// sibling Audit settings through its parent config generator.
	naughtyConfigGen := func(cfg *toyConfig, c fuzz.Continue) {
		c.Fuzz(&cfg.Display)
		cfg.Audit.Enabled = true
		cfg.Audit.Level = secretLayout
	}
	_, displayGen := wellBehavedGenerators()
	f := newCheckedFuzzer(t).Funcs(naughtyConfigGen, displayGen)

	original := toyConfig{
		Display: displaySettings{Font: "keep", Layout: 9},
		Labels:  [2]string{"a", "b"},
	}
	before := original
	err := f.FuzzWithPermissions(&original, fuzz.FieldPermission{
		typeConfig:  {"Display"},
		typeDisplay: {"Font", "Layout"},
	})
	if err == nil {
		t.Fatal("expected a permission violation")
	}
	permErr, ok := err.(*fuzz.PermissionError)
	if !ok {
		t.Fatalf("expected *fuzz.PermissionError, got %T", err)
	}
	if permErr.Generator != typeConfig {
		t.Fatalf("responsible generator = %v, want %v", permErr.Generator, typeConfig)
	}
	if permErr.FieldPath != "Audit.Enabled" && permErr.FieldPath != "Audit.Level" {
		t.Fatalf("unexpected field path %q", permErr.FieldPath)
	}
	if !strings.Contains(err.Error(), typeConfig.String()) {
		t.Fatalf("error %q does not name the responsible generator", err.Error())
	}
	if strings.Contains(err.Error(), "keep") || strings.Contains(err.Error(), "12345") {
		t.Fatalf("error message must not contain field values: %q", err.Error())
	}
	if !reflect.DeepEqual(original, before) {
		t.Fatalf("target object was modified after a violation: %+v", original)
	}
}

func TestNestedDelegationViolationChargedToReceiver(t *testing.T) {
	configGen, _ := wellBehavedGenerators()
	// The display generator writes Layout although only Font is permitted.
	naughtyDisplayGen := func(d *displaySettings, _ fuzz.Continue) {
		d.Font = "fixed-font"
		d.Layout = 7
	}
	f := newCheckedFuzzer(t).Funcs(configGen, naughtyDisplayGen)

	var cfg toyConfig
	err := f.FuzzWithPermissions(&cfg, fuzz.FieldPermission{
		typeConfig:  {"Display"},
		typeDisplay: {"Font"},
	})
	if err == nil {
		t.Fatal("expected a permission violation from the nested generator")
	}
	permErr := err.(*fuzz.PermissionError)
	if permErr.Generator != typeDisplay {
		t.Fatalf("responsible generator = %v, want %v", permErr.Generator, typeDisplay)
	}
	if permErr.FieldPath != "Display.Layout" || permErr.RelativePath != "Layout" {
		t.Fatalf("unexpected paths: field=%q relative=%q", permErr.FieldPath, permErr.RelativePath)
	}
	if cfg != (toyConfig{}) {
		t.Fatalf("target object must stay untouched after violation, got %+v", cfg)
	}
}

func TestDelegationOnlyCoversPassedSubstruct(t *testing.T) {
	// After delegating Display, the parent callback edits Audit itself. The
	// delegation must not blanket-cover the whole parent object.
	configGen := func(cfg *toyConfig, c fuzz.Continue) {
		c.Fuzz(&cfg.Display)
		cfg.Audit.Level = 5
	}
	_, displayGen := wellBehavedGenerators()
	f := newCheckedFuzzer(t).Funcs(configGen, displayGen)

	var cfg toyConfig
	err := f.FuzzWithPermissions(&cfg, fuzz.FieldPermission{
		typeConfig:  {"Display"},
		typeDisplay: {"Font", "Layout"},
	})
	if err == nil {
		t.Fatal("expected a permission violation for the post-delegation write")
	}
	permErr := err.(*fuzz.PermissionError)
	if permErr.Generator != typeConfig || permErr.FieldPath != "Audit.Level" {
		t.Fatalf("unexpected attribution: generator=%v field=%q", permErr.Generator, permErr.FieldPath)
	}
}

func TestFuzzNoCustomDelegationSemantics(t *testing.T) {
	innerCalls, outerCalls := 0, 0
	innerGen := func(s *innerSettings, _ fuzz.Continue) {
		innerCalls++
		s.Value = 11
	}
	outerGen := func(*outerSettings, fuzz.Continue) {
		outerCalls++
	}
	holderGen := func(h *holderConfig, c fuzz.Continue) {
		// NoCustom only suppresses the custom func for Outer itself; the
		// registered generator for the nested Inner struct still fires.
		c.FuzzNoCustom(&h.Outer)
	}
	f := newCheckedFuzzer(t).Funcs(holderGen, outerGen, innerGen)

	perms := fuzz.FieldPermission{
		typeHolder: {"Outer"},
		typeInner:  {"Value"},
	}
	var h holderConfig
	if err := f.FuzzWithPermissions(&h, perms); err != nil {
		t.Fatalf("unexpected permission error: %v", err)
	}
	if outerCalls != 0 {
		t.Fatalf("FuzzNoCustom must skip the custom func for the passed sub-struct, calls=%d", outerCalls)
	}
	if innerCalls != 1 {
		t.Fatalf("NoCustom must not be inherited by nested structs, inner calls=%d", innerCalls)
	}
	if h.Outer.Inner.Value != 11 {
		t.Fatalf("nested generator did not run: %+v", h.Outer)
	}
	if h.Outer.Name == "" {
		t.Fatal("default generation should have filled the outer name")
	}

	// Default generation requested through FuzzNoCustom is charged to the
	// calling generator: an Outer field outside its permission is a violation
	// attributed to the holder generator.
	innerCalls = 0
	strictHolder := fuzz.FieldPermission{
		typeHolder: {"Outer.Inner"},
		typeInner:  {"Value"},
	}
	var h2 holderConfig
	err := f.FuzzWithPermissions(&h2, strictHolder)
	if err == nil {
		t.Fatal("expected a violation for default-generated Outer.Name")
	}
	permErr := err.(*fuzz.PermissionError)
	if permErr.Generator != typeHolder || permErr.FieldPath != "Outer.Name" {
		t.Fatalf("unexpected attribution: generator=%v field=%q", permErr.Generator, permErr.FieldPath)
	}
}

func TestRestoredValueCountsAsUnchanged(t *testing.T) {
	// Layout is not permitted, but the callback puts the original value back.
	gen := func(d *displaySettings, _ fuzz.Continue) {
		original := d.Layout
		d.Layout = original + 999
		d.Layout = original
		d.Font = "fixed-font"
	}
	f := newCheckedFuzzer(t).Funcs(gen)

	var cfg displaySettings
	if err := f.FuzzWithPermissions(&cfg, fuzz.FieldPermission{
		typeDisplay: {"Font"},
	}); err != nil {
		t.Fatalf("writing the original value back must not be a violation: %v", err)
	}
	if cfg.Font != "fixed-font" || cfg.Layout != 0 {
		t.Fatalf("unexpected result: %+v", cfg)
	}
}

func TestArrayFieldsAreLeafUnits(t *testing.T) {
	gen := func(cfg *toyConfig, c fuzz.Continue) {
		c.Fuzz(&cfg.Labels)
	}
	f := newCheckedFuzzer(t).Funcs(gen)

	var cfg toyConfig
	if err := f.FuzzWithPermissions(&cfg, fuzz.FieldPermission{
		typeConfig: {"Labels"},
	}); err != nil {
		t.Fatalf("unexpected permission error: %v", err)
	}
	if cfg.Labels == [2]string{} {
		t.Fatal("array field was not fuzzed")
	}

	// Without the Labels permission the default-generated array is a violation.
	var cfg2 toyConfig
	err := f.FuzzWithPermissions(&cfg2, fuzz.FieldPermission{
		typeConfig: {"Retries"},
	})
	if err == nil {
		t.Fatal("expected a violation for the unpermitted array field")
	}
	permErr := err.(*fuzz.PermissionError)
	if permErr.FieldPath != "Labels" {
		t.Fatalf("array should be reported at its field path, got %q", permErr.FieldPath)
	}
}

func TestArrayOfStructsStaysOneResponsibleUnit(t *testing.T) {
	elementCalls := 0
	elementGen := func(e *arrayElement, _ fuzz.Continue) {
		elementCalls++
		e.Value = 9
	}
	holderGen := func(h *arrayHolder, c fuzz.Continue) {
		// Default array filling still dispatches the element generator, but the
		// whole array must remain attributed to the holder.
		c.Fuzz(&h.Items)
	}
	f := newCheckedFuzzer(t).Funcs(holderGen, elementGen)

	var h arrayHolder
	if err := f.FuzzWithPermissions(&h, fuzz.FieldPermission{
		typeArrayHolder: {"Items"},
	}); err != nil {
		t.Fatalf("unexpected permission error: %v", err)
	}
	if elementCalls != 2 || h.Items[0].Value != 9 || h.Items[1].Value != 9 {
		t.Fatalf("element generators did not run as expected: calls=%d items=%+v", elementCalls, h.Items)
	}

	// Without the Items permission the whole array is a single violation
	// reported at the array path and charged to the holder generator.
	var h2 arrayHolder
	err := f.FuzzWithPermissions(&h2, fuzz.FieldPermission{
		typeArrayHolder: {"Other"},
	})
	if err == nil {
		t.Fatal("expected a violation for the unpermitted array field")
	}
	permErr := err.(*fuzz.PermissionError)
	if permErr.Generator != typeArrayHolder || permErr.FieldPath != "Items" {
		t.Fatalf("unexpected attribution: generator=%v field=%q", permErr.Generator, permErr.FieldPath)
	}
}

func TestSkipFieldsWithPatternStillApplies(t *testing.T) {
	gen := func(d *displaySettings, c fuzz.Continue) {
		c.FuzzNoCustom(d)
		d.Font = "fixed-font"
	}
	f := newCheckedFuzzer(t).
		SkipFieldsWithPattern(regexp.MustCompile("Layout")).
		Funcs(gen)

	var d displaySettings
	if err := f.FuzzWithPermissions(&d, fuzz.FieldPermission{
		typeDisplay: {"Font"},
	}); err != nil {
		t.Fatalf("unexpected permission error: %v", err)
	}
	if d.Layout != 0 {
		t.Fatalf("skipped field must keep its zero value, got %d", d.Layout)
	}
	if d.Font != "fixed-font" {
		t.Fatalf("custom write did not survive: %+v", d)
	}
}

func TestContextDoesNotLeakAcrossCalls(t *testing.T) {
	configGen, displayGen := wellBehavedGenerators()
	f := newCheckedFuzzer(t).Funcs(configGen, displayGen)

	// First call violates (the display generator writes Layout although only
	// Font is permitted) and must leave the target untouched.
	var first toyConfig
	before := first
	err := f.FuzzWithPermissions(&first, fuzz.FieldPermission{
		typeConfig:  {"Display"},
		typeDisplay: {"Font"},
	})
	if err == nil {
		t.Fatal("expected a violation on the first call")
	}
	if !reflect.DeepEqual(first, before) {
		t.Fatalf("first target was modified: %+v", first)
	}

	// A second call on the same fuzzer must start with a clean responsibility
	// context and succeed with the full permissions.
	var second toyConfig
	if err := f.FuzzWithPermissions(&second, wellBehavedPermissions()); err != nil {
		t.Fatalf("second call must not carry over the first call's context: %v", err)
	}
	if second.Display.Font != "fixed-font" || second.Retries != 3 {
		t.Fatalf("second call produced an unexpected result: %+v", second)
	}
	if second.Audit != (auditSettings{}) {
		t.Fatalf("audit settings leaked from the first call: %+v", second.Audit)
	}

	// Plain Fuzz and FuzzNoCustom keep working alongside the checked entry.
	var plain toyConfig
	f.Fuzz(&plain)
	if plain.Display.Font == "" {
		t.Fatal("plain Fuzz no longer dispatches custom generators")
	}
	var noCustom displaySettings
	f.FuzzNoCustom(&noCustom)
	if noCustom.Font == "" || noCustom.Layout == 0 {
		t.Fatal("FuzzNoCustom did not fill the struct")
	}
}

func TestFuzzingLocalVariableIsNotAuditedAsRoot(t *testing.T) {
	_, displayGen := wellBehavedGenerators()
	// Between two permitted root writes, the callback fuzzes a local struct
	// that is not reachable from the root. The local frame must not confuse
	// the root field attribution.
	localGen := func(cfg *toyConfig, c fuzz.Continue) {
		c.Fuzz(&cfg.Display)
		var local displaySettings
		c.Fuzz(&local)
		cfg.Retries = 3
	}
	f := newCheckedFuzzer(t).Funcs(localGen, displayGen)

	var cfg toyConfig
	if err := f.FuzzWithPermissions(&cfg, fuzz.FieldPermission{
		typeConfig:  {"Display", "Retries"},
		typeDisplay: {"Font", "Layout"},
	}); err != nil {
		t.Fatalf("fuzzing a local variable must not produce a root violation: %v", err)
	}
	if cfg.Retries != 3 {
		t.Fatalf("post-delegation root write was lost: %+v", cfg)
	}
}

func TestWildcardPermission(t *testing.T) {
	configGen, displayGen := wellBehavedGenerators()
	f := newCheckedFuzzer(t).Funcs(configGen, displayGen)

	var cfg toyConfig
	// An empty permitted path means "every field".
	if err := f.FuzzWithPermissions(&cfg, fuzz.FieldPermission{
		typeConfig:  {""},
		typeDisplay: {""},
	}); err != nil {
		t.Fatalf("wildcard permission should allow every change: %v", err)
	}
}
