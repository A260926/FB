// This is an application consumer/contract probe, not a batch executor.
package main

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"github.com/graphql-go/graphql"
	"github.com/graphql-go/graphql/app/catalog"
	"github.com/graphql-go/graphql/language/parser"
	"os"
	"reflect"
	"strings"
)

func check(ok bool, detail interface{}) {
	if !ok {
		panic(detail)
	}
}
func newService() *catalog.Service {
	s, e := catalog.Load("fixtures/catalog.json")
	check(e == nil, e)
	return catalog.New(s)
}

// Backend adapters only map input slots to fixture values. Scheduling, grouping,
// output completion and error propagation must come from the GraphQL engine.
func batchOwner(s *catalog.Service, seen *[][]string, trace *[]string) *graphql.Field {
	f := s.OwnerField()
	f.BatchResolve = func(ps []graphql.ResolveParams) ([]graphql.BatchResult, error) {
		if trace != nil {
			*trace = append(*trace, "owners")
		}
		ids := make([]string, len(ps))
		paths := make([]string, len(ps))
		for i, p := range ps {
			ids[i] = p.Source.(catalog.Card).OwnerID
			paths[i] = fmt.Sprint(p.Info.Path.AsArray())
		}
		if seen != nil {
			*seen = append(*seen, paths)
		}
		owners, e := s.Store.OwnersByID(ids)
		if e != nil {
			return nil, e
		}
		out := make([]graphql.BatchResult, len(ps))
		for i, id := range ids {
			out[i].Value = owners[id]
		}
		return out, nil
	}
	return f
}
func batchNames(s *catalog.Service, failSecond bool, trace *[]string) {
	s.OwnerType.AddFieldConfig("name", &graphql.Field{Type: graphql.NewNonNull(graphql.String), BatchResolve: func(ps []graphql.ResolveParams) ([]graphql.BatchResult, error) {
		if trace != nil {
			*trace = append(*trace, "names")
		}
		out := make([]graphql.BatchResult, len(ps))
		for i, p := range ps {
			check(p.Info.FieldName == "name", p.Info)
			out[i].Value = p.Source.(catalog.Owner).Name
			if failSecond && p.Source.(catalog.Owner).ID == "u2" {
				out[i].Error = errors.New("owner name unavailable")
			}
		}
		return out, nil
	}})
}
func query(thunk, more, planned bool) {
	s := newService()
	var seen [][]string
	var trace []string
	field := batchOwner(s, &seen, &trace)
	original := field.BatchResolve
	field.BatchResolve = func(ps []graphql.ResolveParams) ([]graphql.BatchResult, error) {
		for i, p := range ps {
			expected := "first"
			if more && i%2 == 1 {
				expected = "second"
			}
			check(p.Args["tag"] == expected, p.Args)
			check(p.Context.Value("request") == "catalog", "request context lost")
		}
		return original(ps)
	}
	batchNames(s, false, &trace)
	schema, e := s.Schema(field, thunk, true)
	check(e == nil, e)
	ctx := context.WithValue(context.Background(), "request", "catalog")
	var result *graphql.Result
	if planned {
		doc, e := parser.Parse(parser.ParseParams{Source: catalog.Query})
		check(e == nil, e)
		plan, e := graphql.PlanQuery(&schema, doc, "")
		check(e == nil, e)
		result = graphql.ExecutePlan(plan, graphql.ExecuteParams{Schema: schema, Context: ctx, Args: map[string]interface{}{"more": more}})
	} else {
		result = s.Run(ctx, schema, catalog.Query, map[string]interface{}{"more": more})
	}
	check(len(result.Errors) == 0, result.Errors)
	want := [][]string{{"[cards 0 primary]", "[cards 1 primary]", "[cards 2 primary]"}}
	if more {
		want = [][]string{{"[cards 0 primary]", "[cards 0 secondary]", "[cards 1 primary]", "[cards 1 secondary]", "[cards 2 primary]", "[cards 2 secondary]"}}
	}
	check(reflect.DeepEqual(seen, want), seen)
	check(reflect.DeepEqual(trace, []string{"owners", "names"}), trace)
	check(len(s.Store.Calls()) == 1, s.Store.Calls())
	data := result.Data.(map[string]interface{})
	check(data["health"] == "ok", data)
	rows := data["cards"].([]interface{})
	check(len(rows) == 3, rows)
	for i, n := range []string{"Ada", "Lin", "Ada"} {
		row := rows[i].(map[string]interface{})
		check(row["primary"].(map[string]interface{})["name"] == n, row)
		if more {
			check(row["secondary"].(map[string]interface{})["name"] == n, row)
		} else {
			_, exists := row["secondary"]
			check(!exists, row)
		}
	}
}
func nulls(nonNullItems bool) {
	s := newService()
	f := batchOwner(s, nil, nil)
	batchNames(s, true, nil)
	schema, e := s.Schema(f, false, nonNullItems)
	check(e == nil, e)
	r := s.Run(context.Background(), schema, `{health cards{owner{name}}}`, nil)
	check(len(r.Errors) == 1, r.Errors)
	check(reflect.DeepEqual(r.Errors[0].Path, []interface{}{"cards", 1, "owner", "name"}), r.Errors)
	d := r.Data.(map[string]interface{})
	check(d["health"] == "ok", d)
	if nonNullItems {
		check(d["cards"] == nil, d)
	} else {
		rows := d["cards"].([]interface{})
		check(rows[1] == nil, rows)
		check(rows[0].(map[string]interface{})["owner"].(map[string]interface{})["name"] == "Ada", rows)
		check(rows[2] != nil, rows)
	}
}
func mutations() {
	s := newService()
	var trace []string
	f := batchOwner(s, nil, &trace)
	batchNames(s, false, &trace)
	q, e := s.Schema(f, false, true)
	check(e == nil, e)
	outType := q.QueryType().Fields()["cards"].Type
	root := func(name string) *graphql.Field {
		return &graphql.Field{Type: outType, Resolve: func(p graphql.ResolveParams) (interface{}, error) {
			trace = append(trace, name)
			return func() (interface{}, error) { trace = append(trace, name+"-thunk"); return s.Store.Cards, nil }, nil
		}}
	}
	schema, e := graphql.NewSchema(graphql.SchemaConfig{Query: q.QueryType(), Mutation: graphql.NewObject(graphql.ObjectConfig{Name: "Mutation", Fields: graphql.Fields{"first": root("first"), "second": root("second")}})})
	check(e == nil, e)
	r := s.Run(context.Background(), schema, `mutation {first{owner{name}} second{owner{name}}}`, nil)
	check(len(r.Errors) == 0, r.Errors)
	check(reflect.DeepEqual(trace, []string{"first", "first-thunk", "owners", "names", "second", "second-thunk", "owners", "names"}), trace)
	check(len(r.Data.(map[string]interface{})) == 2, r.Data)
}
func batchErrors() {
	for _, kind := range []string{"length", "global", "item"} {
		s := newService()
		f := batchOwner(s, nil, nil)
		f.BatchResolve = func(ps []graphql.ResolveParams) ([]graphql.BatchResult, error) {
			if kind == "global" {
				return nil, errors.New("batch backend unavailable")
			}
			if kind == "length" {
				return []graphql.BatchResult{}, nil
			}
			out := make([]graphql.BatchResult, len(ps))
			for i, p := range ps {
				out[i].Value = s.Store.Owners[p.Source.(catalog.Card).OwnerID]
			}
			out[1].Error = errors.New("item unavailable")
			return out, nil
		}
		// Make owner nullable so every failed occurrence is independently observable.
		f.Type = s.OwnerType
		schema, e := s.Schema(f, false, false)
		check(e == nil, e)
		r := s.Run(context.Background(), schema, `{health cards{owner{name}}}`, nil)
		want := 3
		if kind == "item" {
			want = 1
		}
		check(len(r.Errors) == want, r.Errors)
		if kind == "length" {
			for _, e := range r.Errors {
				check(strings.Contains(e.Message, "batch result count mismatch"), e)
			}
		}
		rows := r.Data.(map[string]interface{})["cards"].([]interface{})
		check(rows[1].(map[string]interface{})["owner"] == nil, rows)
		if kind == "item" {
			check(rows[0].(map[string]interface{})["owner"] != nil, rows)
		}
	}
}
func main() {
	query(false, true, false)
	query(true, true, false)
	query(false, false, true)
	nulls(true)
	nulls(false)
	mutations()
	batchErrors()
	report := map[string]interface{}{"query_batches": 1, "thunk_batches": 1, "nullable_lists": true, "mutation_barrier": true, "batch_errors": true, "checks": "passed"}
	b, e := json.MarshalIndent(report, "", "  ")
	check(e == nil, e)
	check(os.MkdirAll("out", 0755) == nil, "mkdir")
	check(os.WriteFile("out/batch.json", append(b, '\n'), 0644) == nil, "write")
	fmt.Println("BATCH_CONSUMER_OK query=1 thunk=1 nulls=2 mutation=serial errors=isolated")
}
