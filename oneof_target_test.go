package graphql_test

import (
	"fmt"
	"strings"
	"testing"

	"github.com/graphql-go/graphql"
)

// oneOfCounters records resolver invocations per schema. Every invalid OneOf
// request must leave these counters unchanged, proving the request is
// rejected before a business resolver runs.
type oneOfCounters struct {
	find        int
	findWrapped int
	findMany    int
}

// newOneOfSchema builds a schema containing a OneOf "Choice" with scalar
// members covering the non-null edge values (0, false, ""), an ordinary
// "Filter" input object nesting a Choice, and a "Batch" input object
// containing a list of Choice.
func newOneOfSchema(t *testing.T) (graphql.Schema, *oneOfCounters) {
	t.Helper()
	c := &oneOfCounters{}

	choice := graphql.NewInputObject(graphql.InputObjectConfig{
		Name:    "Choice",
		IsOneOf: true,
		Fields: graphql.InputObjectConfigFieldMap{
			"email": &graphql.InputObjectFieldConfig{Type: graphql.String},
			"id":    &graphql.InputObjectFieldConfig{Type: graphql.ID},
			"num":   &graphql.InputObjectFieldConfig{Type: graphql.Int},
			"flag":  &graphql.InputObjectFieldConfig{Type: graphql.Boolean},
			"name":  &graphql.InputObjectFieldConfig{Type: graphql.String},
		},
	})
	filter := graphql.NewInputObject(graphql.InputObjectConfig{
		Name: "Filter",
		Fields: graphql.InputObjectConfigFieldMap{
			"choice": &graphql.InputObjectFieldConfig{Type: choice},
			"tag":    &graphql.InputObjectFieldConfig{Type: graphql.String},
		},
	})
	batch := graphql.NewInputObject(graphql.InputObjectConfig{
		Name: "Batch",
		Fields: graphql.InputObjectConfigFieldMap{
			"choices": &graphql.InputObjectFieldConfig{Type: graphql.NewList(choice)},
		},
	})

	query := graphql.NewObject(graphql.ObjectConfig{
		Name: "Query",
		Fields: graphql.Fields{
			"find": &graphql.Field{
				Type: graphql.String,
				Args: graphql.FieldConfigArgument{
					"by": &graphql.ArgumentConfig{Type: choice},
				},
				Resolve: func(p graphql.ResolveParams) (interface{}, error) {
					c.find++
					by, _ := p.Args["by"].(map[string]interface{})
					for key, value := range by {
						return fmt.Sprintf("%s=%v", key, value), nil
					}
					return "<empty>", nil
				},
			},
			"findWrapped": &graphql.Field{
				Type: graphql.String,
				Args: graphql.FieldConfigArgument{
					"by": &graphql.ArgumentConfig{Type: filter},
				},
				Resolve: func(p graphql.ResolveParams) (interface{}, error) {
					c.findWrapped++
					by, _ := p.Args["by"].(map[string]interface{})
					ch, _ := by["choice"].(map[string]interface{})
					for key, value := range ch {
						return "wrapped:" + fmt.Sprintf("%s=%v", key, value), nil
					}
					return "wrapped:<empty>", nil
				},
			},
			"findMany": &graphql.Field{
				Type: graphql.String,
				Args: graphql.FieldConfigArgument{
					"by": &graphql.ArgumentConfig{Type: batch},
				},
				Resolve: func(p graphql.ResolveParams) (interface{}, error) {
					c.findMany++
					by, _ := p.Args["by"].(map[string]interface{})
					choices, _ := by["choices"].([]interface{})
					return fmt.Sprintf("many:%d", len(choices)), nil
				},
			},
		},
	})

	schema, err := graphql.NewSchema(graphql.SchemaConfig{Query: query})
	if err != nil {
		t.Fatalf("NewSchema with OneOf types failed: %v", err)
	}
	return schema, c
}

func oneOfErrorText(r *graphql.Result) string {
	var b strings.Builder
	for _, e := range r.Errors {
		b.WriteString(e.Message)
		b.WriteByte('\n')
	}
	return b.String()
}

func oneOfDataString(t *testing.T, r *graphql.Result, field string) string {
	t.Helper()
	data, ok := r.Data.(map[string]interface{})
	if !ok {
		t.Fatalf("expected object data, got %#v (errors: %s)", r.Data, oneOfErrorText(r))
	}
	value, ok := data[field].(string)
	if !ok {
		t.Fatalf("expected data.%s string, got %#v (errors: %s)", field, data[field], oneOfErrorText(r))
	}
	return value
}

// schemaWithOneOfArg builds a minimal schema whose only field takes the given
// input type as its "by" argument. It is used by the schema-construction
// tests for invalid OneOf definitions.
func schemaWithOneOfArg(t *testing.T, argType graphql.Input) graphql.Schema {
	t.Helper()
	query := graphql.NewObject(graphql.ObjectConfig{
		Name: "Query",
		Fields: graphql.Fields{
			"pick": &graphql.Field{
				Type: graphql.String,
				Args: graphql.FieldConfigArgument{
					"by": &graphql.ArgumentConfig{Type: argType},
				},
				Resolve: func(p graphql.ResolveParams) (interface{}, error) {
					return "picked", nil
				},
			},
		},
	})
	schema, err := graphql.NewSchema(graphql.SchemaConfig{Query: query})
	if err != nil {
		t.Fatalf("unexpected schema error for %T: %v", argType, err)
	}
	return schema
}

func TestOneOfSchema(t *testing.T) {
	// A valid direct-map OneOf builds and reports IsOneOf.
	direct := graphql.NewInputObject(graphql.InputObjectConfig{
		Name:    "ChoiceDirect",
		IsOneOf: true,
		Fields: graphql.InputObjectConfigFieldMap{
			"email": &graphql.InputObjectFieldConfig{Type: graphql.String},
			"id":    &graphql.InputObjectFieldConfig{Type: graphql.ID},
		},
	})
	if !direct.IsOneOf() {
		t.Fatal("expected InputObject.IsOneOf() to report true")
	}
	schemaWithOneOfArg(t, direct)

	// A valid OneOf whose field map is supplied via thunk is evaluated
	// lazily and works through a request.
	thunkChoice := graphql.NewInputObject(graphql.InputObjectConfig{
		Name:    "ChoiceThunk",
		IsOneOf: true,
		Fields: graphql.InputObjectConfigFieldMapThunk(func() graphql.InputObjectConfigFieldMap {
			return graphql.InputObjectConfigFieldMap{
				"email": &graphql.InputObjectFieldConfig{Type: graphql.String},
			}
		}),
	})
	if !thunkChoice.IsOneOf() {
		t.Fatal("expected thunk OneOf IsOneOf() to report true")
	}
	thunkSchema := schemaWithOneOfArg(t, thunkChoice)
	thunkResult := graphql.Do(graphql.Params{
		Schema:        thunkSchema,
		RequestString: `{ pick(by: { email: "thunk@example.com" }) }`,
	})
	if len(thunkResult.Errors) != 0 {
		t.Fatalf("thunk OneOf valid request failed: %s", oneOfErrorText(thunkResult))
	}
	if got := oneOfDataString(t, thunkResult, "pick"); got != "picked" {
		t.Fatalf("unexpected thunk result %q", got)
	}

	// A OneOf member of NonNull type is rejected at schema construction,
	// with the type and field named in the error.
	badNonNull := graphql.NewInputObject(graphql.InputObjectConfig{
		Name:    "BadNonNullChoice",
		IsOneOf: true,
		Fields: graphql.InputObjectConfigFieldMap{
			"id": &graphql.InputObjectFieldConfig{Type: graphql.NewNonNull(graphql.ID)},
		},
	})
	badQuery := graphql.NewObject(graphql.ObjectConfig{
		Name: "Query",
		Fields: graphql.Fields{
			"pick": &graphql.Field{
				Type: graphql.String,
				Args: graphql.FieldConfigArgument{
					"by": &graphql.ArgumentConfig{Type: badNonNull},
				},
			},
		},
	})
	if _, err := graphql.NewSchema(graphql.SchemaConfig{Query: badQuery}); err == nil ||
		!strings.Contains(err.Error(), "BadNonNullChoice") ||
		!strings.Contains(err.Error(), `"id"`) {
		t.Fatalf("expected schema error naming BadNonNullChoice.id, got: %v", err)
	}

	// A non-nil member default is rejected (the historical DefaultValue path).
	badDefault := graphql.NewInputObject(graphql.InputObjectConfig{
		Name:    "BadDefaultChoice",
		IsOneOf: true,
		Fields: graphql.InputObjectConfigFieldMap{
			"email": &graphql.InputObjectFieldConfig{Type: graphql.String, DefaultValue: "nobody@example.com"},
		},
	})
	badQuery = graphql.NewObject(graphql.ObjectConfig{
		Name: "Query",
		Fields: graphql.Fields{
			"pick": &graphql.Field{
				Type: graphql.String,
				Args: graphql.FieldConfigArgument{
					"by": &graphql.ArgumentConfig{Type: badDefault},
				},
			},
		},
	})
	if _, err := graphql.NewSchema(graphql.SchemaConfig{Query: badQuery}); err == nil ||
		!strings.Contains(err.Error(), "BadDefaultChoice") ||
		!strings.Contains(err.Error(), `"email"`) {
		t.Fatalf("expected schema error naming BadDefaultChoice.email, got: %v", err)
	}

	// An explicitly declared nil default (DefaultValueSet=true,
	// DefaultValue=nil) must be detected even though the value itself is
	// nil: DefaultValue alone cannot distinguish "unset" from "explicit nil".
	badNilDefault := graphql.NewInputObject(graphql.InputObjectConfig{
		Name:    "BadNilDefaultChoice",
		IsOneOf: true,
		Fields: graphql.InputObjectConfigFieldMap{
			"email": &graphql.InputObjectFieldConfig{
				Type:            graphql.String,
				DefaultValue:    nil,
				DefaultValueSet: true,
			},
		},
	})
	badQuery = graphql.NewObject(graphql.ObjectConfig{
		Name: "Query",
		Fields: graphql.Fields{
			"pick": &graphql.Field{
				Type: graphql.String,
				Args: graphql.FieldConfigArgument{
					"by": &graphql.ArgumentConfig{Type: badNilDefault},
				},
			},
		},
	})
	if _, err := graphql.NewSchema(graphql.SchemaConfig{Query: badQuery}); err == nil ||
		!strings.Contains(err.Error(), "BadNilDefaultChoice") ||
		!strings.Contains(err.Error(), `"email"`) ||
		!strings.Contains(err.Error(), "default") {
		t.Fatalf("expected schema error naming explicit nil default on BadNilDefaultChoice.email, got: %v", err)
	}

	// Invalid constraints inside a thunk-provided map are checked after the
	// thunk is evaluated, not skipped because fields are deferred.
	badThunk := graphql.NewInputObject(graphql.InputObjectConfig{
		Name:    "BadThunkChoice",
		IsOneOf: true,
		Fields: graphql.InputObjectConfigFieldMapThunk(func() graphql.InputObjectConfigFieldMap {
			return graphql.InputObjectConfigFieldMap{
				"a": &graphql.InputObjectFieldConfig{Type: graphql.NewNonNull(graphql.String)},
			}
		}),
	})
	badQuery = graphql.NewObject(graphql.ObjectConfig{
		Name: "Query",
		Fields: graphql.Fields{
			"pick": &graphql.Field{
				Type: graphql.String,
				Args: graphql.FieldConfigArgument{
					"by": &graphql.ArgumentConfig{Type: badThunk},
				},
			},
		},
	})
	if _, err := graphql.NewSchema(graphql.SchemaConfig{Query: badQuery}); err == nil ||
		!strings.Contains(err.Error(), "BadThunkChoice") ||
		!strings.Contains(err.Error(), `"a"`) {
		t.Fatalf("expected thunk schema error naming BadThunkChoice.a, got: %v", err)
	}

	// Control: an ordinary (non-OneOf) input object with an explicit nil
	// default plus DefaultValueSet still builds, and the flag does not
	// reinterpret ordinary default coercion.
	plainNilDefault := graphql.NewInputObject(graphql.InputObjectConfig{
		Name: "PlainNilDefault",
		Fields: graphql.InputObjectConfigFieldMap{
			"note": &graphql.InputObjectFieldConfig{
				Type:            graphql.String,
				DefaultValue:    nil,
				DefaultValueSet: true,
			},
		},
	})
	plainSchema := schemaWithOneOfArg(t, plainNilDefault)
	plainResult := graphql.Do(graphql.Params{
		Schema:        plainSchema,
		RequestString: `{ pick(by: {}) }`,
	})
	if len(plainResult.Errors) != 0 {
		t.Fatalf("ordinary input with explicit nil default should remain valid: %s", oneOfErrorText(plainResult))
	}

	// Control: an ordinary input object's non-nil default keeps being filled
	// in exactly as before.
	plainDefault := graphql.NewInputObject(graphql.InputObjectConfig{
		Name: "PlainDefault",
		Fields: graphql.InputObjectConfigFieldMap{
			"note": &graphql.InputObjectFieldConfig{
				Type:         graphql.String,
				DefaultValue: "fallback-note",
			},
		},
	})
	plainQuery := graphql.NewObject(graphql.ObjectConfig{
		Name: "Query",
		Fields: graphql.Fields{
			"pick": &graphql.Field{
				Type: graphql.String,
				Args: graphql.FieldConfigArgument{
					"by": &graphql.ArgumentConfig{Type: plainDefault},
				},
				Resolve: func(p graphql.ResolveParams) (interface{}, error) {
					by, _ := p.Args["by"].(map[string]interface{})
					return by["note"], nil
				},
			},
		},
	})
	plainDefaultSchema, err := graphql.NewSchema(graphql.SchemaConfig{Query: plainQuery})
	if err != nil {
		t.Fatalf("ordinary default schema failed: %v", err)
	}
	defaultResult := graphql.Do(graphql.Params{
		Schema:        plainDefaultSchema,
		RequestString: `{ pick(by: {}) }`,
	})
	if len(defaultResult.Errors) != 0 {
		t.Fatalf("ordinary default request failed: %s", oneOfErrorText(defaultResult))
	}
	if got := oneOfDataString(t, defaultResult, "pick"); got != "fallback-note" {
		t.Fatalf("ordinary default behavior changed: got %q", got)
	}
}

func TestOneOfLiterals(t *testing.T) {
	schema, c := newOneOfSchema(t)

	validCases := []struct {
		name  string
		query string
		field string
		want  string
	}{
		{"email", `{ find(by: { email: "ada@example.com" }) }`, "find", "email=ada@example.com"},
		{"id", `{ find(by: { id: "42" }) }`, "find", "id=42"},
		{"zero int is non-null", `{ find(by: { num: 0 }) }`, "find", "num=0"},
		{"false boolean is non-null", `{ find(by: { flag: false }) }`, "find", "flag=false"},
		{"empty string is non-null", `{ find(by: { name: "" }) }`, "find", "name="},
		{"nested ordinary object", `{ findWrapped(by: { choice: { email: "wrapped@x" } }) }`, "findWrapped", "wrapped:email=wrapped@x"},
		{"nested list", `{ findMany(by: { choices: [ { email: "a@x" }, { id: "9" } ] }) }`, "findMany", "many:2"},
		{"nested list one element", `{ findMany(by: { choices: [ { num: 0 } ] }) }`, "findMany", "many:1"},
	}
	for _, tc := range validCases {
		t.Run("valid/"+tc.name, func(t *testing.T) {
			before := c.find + c.findWrapped + c.findMany
			r := graphql.Do(graphql.Params{Schema: schema, RequestString: tc.query})
			if len(r.Errors) != 0 {
				t.Fatalf("expected valid request, got errors: %s", oneOfErrorText(r))
			}
			if got := oneOfDataString(t, r, tc.field); got != tc.want {
				t.Fatalf("data = %q, want %q", got, tc.want)
			}
			after := c.find + c.findWrapped + c.findMany
			if after != before+1 {
				t.Fatalf("resolver calls delta = %d, want 1 (counters: find=%d wrapped=%d many=%d)",
					after-before, c.find, c.findWrapped, c.findMany)
			}
		})
	}

	invalidCases := []struct {
		name     string
		query    string
		wantSubs []string
		counter  func() int
	}{
		{
			name:     "empty object",
			query:    `{ find(by: {}) }`,
			wantSubs: []string{`Choice`, `exactly one`},
			counter:  func() int { return c.find },
		},
		{
			name:     "two members",
			query:    `{ find(by: { email: "a@x", id: "42" }) }`,
			wantSubs: []string{`Choice`, `"email"`, `"id"`, `exactly one`},
			counter:  func() int { return c.find },
		},
		{
			name:     "two members one with zero value",
			query:    `{ find(by: { email: "a@x", num: 0 }) }`,
			wantSubs: []string{`Choice`, `exactly one`},
			counter:  func() int { return c.find },
		},
		{
			name:     "wrong scalar type still checked",
			query:    `{ find(by: { num: "not-an-int" }) }`,
			wantSubs: []string{`Int`},
			counter:  func() int { return c.find },
		},
		{
			name:     "nested empty oneof in ordinary object",
			query:    `{ findWrapped(by: { choice: {} }) }`,
			wantSubs: []string{`Choice`, `In field "choice"`, `exactly one`},
			counter:  func() int { return c.findWrapped },
		},
		{
			name:     "nested list with empty oneof element",
			query:    `{ findMany(by: { choices: [ { email: "ok@x" }, {} ] }) }`,
			wantSubs: []string{`Choice`, `In field "choices"`, `In element`},
			counter:  func() int { return c.findMany },
		},
		{
			name:     "nested list with two-member oneof element",
			query:    `{ findMany(by: { choices: [ { email: "a@x", id: "1" } ] }) }`,
			wantSubs: []string{`Choice`, `In field "choices"`, `exactly one`},
			counter:  func() int { return c.findMany },
		},
	}
	for _, tc := range invalidCases {
		t.Run("invalid/"+tc.name, func(t *testing.T) {
			before := tc.counter()
			r := graphql.Do(graphql.Params{Schema: schema, RequestString: tc.query})
			if len(r.Errors) == 0 {
				t.Fatalf("expected errors for %s but request succeeded: %#v", tc.name, r.Data)
			}
			text := oneOfErrorText(r)
			for _, want := range tc.wantSubs {
				if !strings.Contains(text, want) {
					t.Errorf("error text %q does not contain %q", text, want)
				}
			}
			if after := tc.counter(); after != before {
				t.Fatalf("resolver was called for invalid request %s (counter %d -> %d)", tc.name, before, after)
			}
		})
	}

	// After all the rejected requests the same schema still serves a valid
	// request; no per-request coercion state leaked into the shared schema.
	t.Run("valid request after errors", func(t *testing.T) {
		before := c.find
		r := graphql.Do(graphql.Params{
			Schema:        schema,
			RequestString: `{ find(by: { email: "after-errors@x" }) }`,
		})
		if len(r.Errors) != 0 {
			t.Fatalf("valid request after errors failed: %s", oneOfErrorText(r))
		}
		if got := oneOfDataString(t, r, "find"); got != "email=after-errors@x" {
			t.Fatalf("unexpected result %q", got)
		}
		if c.find != before+1 {
			t.Fatalf("expected exactly one resolver call after recovery, delta=%d", c.find-before)
		}
	})
}

func TestOneOfVariables(t *testing.T) {
	schema, c := newOneOfSchema(t)

	t.Run("whole oneof variable from map valid", func(t *testing.T) {
		before := c.find
		choiceMap := map[string]interface{}{"email": "var@example.com"}
		vars := map[string]interface{}{"v": choiceMap}
		r := graphql.Do(graphql.Params{
			Schema:         schema,
			RequestString:  `query($v: Choice) { find(by: $v) }`,
			VariableValues: vars,
		})
		if len(r.Errors) != 0 {
			t.Fatalf("valid variable OneOf rejected: %s", oneOfErrorText(r))
		}
		if got := oneOfDataString(t, r, "find"); got != "email=var@example.com" {
			t.Fatalf("unexpected data %q", got)
		}
		if c.find != before+1 {
			t.Fatalf("resolver call delta=%d want 1", c.find-before)
		}
		// The caller-provided map must not be mutated by coercion.
		if len(choiceMap) != 1 || choiceMap["email"] != "var@example.com" {
			t.Fatalf("caller map was mutated: %#v", choiceMap)
		}
	})

	mapInvalidCases := []struct {
		name    string
		value   map[string]interface{}
		wantSub []string
	}{
		{"empty map", map[string]interface{}{}, []string{`Choice`, `exactly one`}},
		{"explicit nil selected", map[string]interface{}{"email": nil}, []string{`Choice`, `field "email"`, `non-null`}},
		{"two members", map[string]interface{}{"email": "a@x", "id": "1"}, []string{`Choice`, `exactly one`}},
		{"two members with zero and false values", map[string]interface{}{"num": 0, "flag": false}, []string{`Choice`, `exactly one`}},
	}
	for _, tc := range mapInvalidCases {
		t.Run("variable map/"+tc.name, func(t *testing.T) {
			before := c.find
			input := map[string]interface{}{"v": tc.value}
			r := graphql.Do(graphql.Params{
				Schema:         schema,
				RequestString:  `query($v: Choice) { find(by: $v) }`,
				VariableValues: input,
			})
			if len(r.Errors) == 0 {
				t.Fatalf("expected variable map %s to be rejected", tc.name)
			}
			text := oneOfErrorText(r)
			for _, want := range tc.wantSub {
				if !strings.Contains(text, want) {
					t.Errorf("error text %q does not contain %q", text, want)
				}
			}
			if c.find != before {
				t.Fatalf("resolver called for invalid variable map %s", tc.name)
			}
		})
	}

	t.Run("nested oneof inside variable ordinary object", func(t *testing.T) {
		before := c.findWrapped
		wrapped := map[string]interface{}{"choice": map[string]interface{}{"id": "7"}, "tag": "t"}
		r := graphql.Do(graphql.Params{
			Schema:         schema,
			RequestString:  `query($w: Filter) { findWrapped(by: $w) }`,
			VariableValues: map[string]interface{}{"w": wrapped},
		})
		if len(r.Errors) != 0 {
			t.Fatalf("valid nested variable rejected: %s", oneOfErrorText(r))
		}
		if got := oneOfDataString(t, r, "findWrapped"); got != "wrapped:id=7" {
			t.Fatalf("unexpected data %q", got)
		}
		if c.findWrapped != before+1 {
			t.Fatalf("resolver delta=%d want 1", c.findWrapped-before)
		}

		before = c.findWrapped
		bad := map[string]interface{}{"choice": map[string]interface{}{}}
		r = graphql.Do(graphql.Params{
			Schema:         schema,
			RequestString:  `query($w: Filter) { findWrapped(by: $w) }`,
			VariableValues: map[string]interface{}{"w": bad},
		})
		if len(r.Errors) == 0 {
			t.Fatal("expected nested empty OneOf variable to be rejected")
		}
		text := oneOfErrorText(r)
		for _, want := range []string{`Choice`, `In field "choice"`} {
			if !strings.Contains(text, want) {
				t.Errorf("error text %q does not contain %q", text, want)
			}
		}
		if c.findWrapped != before {
			t.Fatal("resolver called for invalid nested variable")
		}
		if len(bad["choice"].(map[string]interface{})) != 0 {
			t.Fatalf("caller nested map mutated: %#v", bad)
		}
	})

	t.Run("oneof list inside variable", func(t *testing.T) {
		before := c.findMany
		r := graphql.Do(graphql.Params{
			Schema:        schema,
			RequestString: `query($b: Batch) { findMany(by: $b) }`,
			VariableValues: map[string]interface{}{
				"b": map[string]interface{}{
					"choices": []interface{}{
						map[string]interface{}{"email": "a@x"},
						map[string]interface{}{"id": "9"},
					},
				},
			},
		})
		if len(r.Errors) != 0 {
			t.Fatalf("valid list variable rejected: %s", oneOfErrorText(r))
		}
		if got := oneOfDataString(t, r, "findMany"); got != "many:2" {
			t.Fatalf("unexpected data %q", got)
		}
		if c.findMany != before+1 {
			t.Fatalf("resolver delta=%d want 1", c.findMany-before)
		}

		before = c.findMany
		r = graphql.Do(graphql.Params{
			Schema:        schema,
			RequestString: `query($b: Batch) { findMany(by: $b) }`,
			VariableValues: map[string]interface{}{
				"b": map[string]interface{}{
					"choices": []interface{}{
						map[string]interface{}{"email": "ok@x"},
						map[string]interface{}{},
					},
				},
			},
		})
		if len(r.Errors) == 0 {
			t.Fatal("expected list with empty OneOf element to be rejected")
		}
		text := oneOfErrorText(r)
		for _, want := range []string{`Choice`, `In field "choices"`, `In element`} {
			if !strings.Contains(text, want) {
				t.Errorf("error text %q does not contain %q", text, want)
			}
		}
		if c.findMany != before {
			t.Fatal("resolver called for invalid list variable")
		}
	})

	t.Run("variable default valid oneof", func(t *testing.T) {
		before := c.find
		r := graphql.Do(graphql.Params{
			Schema:        schema,
			RequestString: `query($v: Choice = { email: "default@example.com" }) { find(by: $v) }`,
		})
		if len(r.Errors) != 0 {
			t.Fatalf("valid OneOf variable default rejected: %s", oneOfErrorText(r))
		}
		if got := oneOfDataString(t, r, "find"); got != "email=default@example.com" {
			t.Fatalf("unexpected default data %q", got)
		}
		if c.find != before+1 {
			t.Fatalf("resolver delta=%d want 1", c.find-before)
		}
	})

	defaultInvalidCases := []struct {
		name    string
		query   string
		wantSub []string
		counter func() int
	}{
		{"empty default", `query($v: Choice = {}) { find(by: $v) }`, []string{`Choice`, `default`}, func() int { return c.find }},
		{"two-member default", `query($v: Choice = { email: "a@x", id: "1" }) { find(by: $v) }`, []string{`Choice`, `exactly one`}, func() int { return c.find }},
		{"nested empty default", `query($w: Filter = { choice: {} }) { findWrapped(by: $w) }`, []string{`Choice`, `choice`}, func() int { return c.findWrapped }},
	}
	for _, tc := range defaultInvalidCases {
		t.Run("variable default/"+tc.name, func(t *testing.T) {
			before := tc.counter()
			r := graphql.Do(graphql.Params{Schema: schema, RequestString: tc.query})
			if len(r.Errors) == 0 {
				t.Fatalf("expected invalid variable default %s rejected", tc.name)
			}
			text := oneOfErrorText(r)
			for _, want := range tc.wantSub {
				if !strings.Contains(text, want) {
					t.Errorf("error text %q does not contain %q", text, want)
				}
			}
			if tc.counter() != before {
				t.Fatalf("resolver called for invalid default %s", tc.name)
			}
		})
	}

	t.Run("oneof member directly references non-null variable", func(t *testing.T) {
		before := c.find
		r := graphql.Do(graphql.Params{
			Schema:         schema,
			RequestString:  `query($e: String!) { find(by: { email: $e }) }`,
			VariableValues: map[string]interface{}{"e": "member@x"},
		})
		if len(r.Errors) != 0 {
			t.Fatalf("non-null member variable rejected: %s", oneOfErrorText(r))
		}
		if got := oneOfDataString(t, r, "find"); got != "email=member@x" {
			t.Fatalf("unexpected data %q", got)
		}
		if c.find != before+1 {
			t.Fatalf("resolver delta=%d want 1", c.find-before)
		}
	})

	memberVarInvalidCases := []struct {
		name    string
		query   string
		vars    map[string]interface{}
		wantSub []string
		counter func() int
	}{
		{
			// The exact case called out in the task: a nullable variable
			// with a default is still invalid in OneOf member position.
			name:    "nullable variable with default",
			query:   `query($e: String = "a") { find(by: { email: $e }) }`,
			vars:    nil,
			wantSub: []string{`$e`, `Choice`, `"email"`, `non-null`},
			counter: func() int { return c.find },
		},
		{
			name:    "nullable variable provided in map",
			query:   `query($e: String) { find(by: { email: $e }) }`,
			vars:    map[string]interface{}{"e": "provided@x"},
			wantSub: []string{`$e`, `Choice`, `"email"`},
			counter: func() int { return c.find },
		},
		{
			name:    "nullable variable in nested list member",
			query:   `query($e: String) { findMany(by: { choices: [ { email: $e } ] }) }`,
			vars:    map[string]interface{}{"e": "nested@x"},
			wantSub: []string{`$e`, `Choice`, `"email"`},
			counter: func() int { return c.findMany },
		},
		{
			// A declared NonNull variable still must match the member's
			// scalar type; the ordinary subtype check is not skipped.
			name:    "non-null variable of incompatible type",
			query:   `query($e: Int!) { find(by: { email: $e }) }`,
			vars:    map[string]interface{}{"e": 7},
			wantSub: []string{`$e`, `expecting type "String"`},
			counter: func() int { return c.find },
		},
	}
	for _, tc := range memberVarInvalidCases {
		t.Run("member variable/"+tc.name, func(t *testing.T) {
			before := tc.counter()
			r := graphql.Do(graphql.Params{
				Schema:         schema,
				RequestString:  tc.query,
				VariableValues: tc.vars,
			})
			if len(r.Errors) == 0 {
				t.Fatalf("expected OneOf member variable case %s rejected", tc.name)
			}
			text := oneOfErrorText(r)
			for _, want := range tc.wantSub {
				if !strings.Contains(text, want) {
					t.Errorf("error text %q does not contain %q", text, want)
				}
			}
			if tc.counter() != before {
				t.Fatalf("resolver called for invalid member variable %s", tc.name)
			}
		})
	}

	t.Run("valid request after variable errors", func(t *testing.T) {
		before := c.find
		r := graphql.Do(graphql.Params{
			Schema:         schema,
			RequestString:  `query($v: Choice) { find(by: $v) }`,
			VariableValues: map[string]interface{}{"v": map[string]interface{}{"email": "recovery@x"}},
		})
		if len(r.Errors) != 0 {
			t.Fatalf("recovery request failed: %s", oneOfErrorText(r))
		}
		if got := oneOfDataString(t, r, "find"); got != "email=recovery@x" {
			t.Fatalf("recovery data = %q", got)
		}
		if c.find != before+1 {
			t.Fatalf("recovery resolver delta=%d want 1", c.find-before)
		}
	})
}

func TestOneOfIntrospection(t *testing.T) {
	choice := graphql.NewInputObject(graphql.InputObjectConfig{
		Name:    "Choice",
		IsOneOf: true,
		Fields: graphql.InputObjectConfigFieldMap{
			"email": &graphql.InputObjectFieldConfig{Type: graphql.String},
			"id":    &graphql.InputObjectFieldConfig{Type: graphql.ID},
		},
	})
	plain := graphql.NewInputObject(graphql.InputObjectConfig{
		Name: "PlainInput",
		Fields: graphql.InputObjectConfigFieldMap{
			"note": &graphql.InputObjectFieldConfig{Type: graphql.String},
		},
	})
	query := graphql.NewObject(graphql.ObjectConfig{
		Name: "Query",
		Fields: graphql.Fields{
			"hello": &graphql.Field{Type: graphql.String, Resolve: func(p graphql.ResolveParams) (interface{}, error) {
				return "world", nil
			}},
		},
	})
	schema, err := graphql.NewSchema(graphql.SchemaConfig{
		Query: query,
		Types: []graphql.Type{choice, plain},
	})
	if err != nil {
		t.Fatalf("NewSchema: %v", err)
	}

	// Direct metadata agrees with introspection for the OneOf type.
	if !choice.IsOneOf() {
		t.Fatal("choice.IsOneOf() = false, want true")
	}
	if plain.IsOneOf() {
		t.Fatal("plain.IsOneOf() = true, want false")
	}

	queryType := func(q string) map[string]interface{} {
		t.Helper()
		r := graphql.Do(graphql.Params{Schema: schema, RequestString: q})
		if len(r.Errors) != 0 {
			t.Fatalf("introspection query %q failed: %s", q, oneOfErrorText(r))
		}
		data, ok := r.Data.(map[string]interface{})
		if !ok {
			t.Fatalf("data not map: %#v", r.Data)
		}
		typ, ok := data["__type"].(map[string]interface{})
		if !ok {
			t.Fatalf("__type not map: %#v", data["__type"])
		}
		return typ
	}

	choiceType := queryType(`{ __type(name: "Choice") { kind name isOneOf } }`)
	if choiceType["kind"] != graphql.TypeKindInputObject {
		t.Fatalf("Choice.kind = %v, want %q", choiceType["kind"], graphql.TypeKindInputObject)
	}
	if choiceType["name"] != "Choice" {
		t.Fatalf("Choice.name = %v", choiceType["name"])
	}
	if isOneOf, ok := choiceType["isOneOf"].(bool); !ok || !isOneOf {
		t.Fatalf("Choice.isOneOf = %#v, want true", choiceType["isOneOf"])
	}

	plainType := queryType(`{ __type(name: "PlainInput") { name isOneOf } }`)
	if isOneOf, ok := plainType["isOneOf"].(bool); !ok || isOneOf {
		t.Fatalf("PlainInput.isOneOf = %#v, want false", plainType["isOneOf"])
	}

	// Non-input types report null (the field is nullable Boolean).
	stringType := queryType(`{ __type(name: "String") { name isOneOf } }`)
	if stringType["isOneOf"] != nil {
		t.Fatalf("String.isOneOf = %#v, want nil", stringType["isOneOf"])
	}
	queryRootType := queryType(`{ __type(name: "Query") { name isOneOf } }`)
	if queryRootType["isOneOf"] != nil {
		t.Fatalf("Query.isOneOf = %#v, want nil", queryRootType["isOneOf"])
	}

	// The __Type introspection type itself exposes the isOneOf field.
	typeMeta := queryType(`{ __type(name: "__Type") { fields { name } } }`)
	fields, ok := typeMeta["fields"].([]interface{})
	if !ok {
		t.Fatalf("__Type.fields not a list: %#v", typeMeta["fields"])
	}
	found := false
	for _, f := range fields {
		fm, _ := f.(map[string]interface{})
		if fm["name"] == "isOneOf" {
			found = true
		}
	}
	if !found {
		t.Fatal("__Type does not expose isOneOf field")
	}

	// End-to-end introspection of the whole schema surfaces the flag for
	// every type without errors.
	full := graphql.Do(graphql.Params{
		Schema:        schema,
		RequestString: `{ __schema { types { name kind isOneOf } } }`,
	})
	if len(full.Errors) != 0 {
		t.Fatalf("full schema introspection failed: %s", oneOfErrorText(full))
	}
	fullData, _ := full.Data.(map[string]interface{})
	schemaData, _ := fullData["__schema"].(map[string]interface{})
	types, _ := schemaData["types"].([]interface{})
	sawChoice := false
	for _, item := range types {
		tm, _ := item.(map[string]interface{})
		if tm["name"] == "Choice" {
			sawChoice = true
			if v, ok := tm["isOneOf"].(bool); !ok || !v {
				t.Fatalf("full introspection Choice.isOneOf = %#v want true", tm["isOneOf"])
			}
		}
	}
	if !sawChoice {
		t.Fatal("full introspection did not list Choice")
	}
}
