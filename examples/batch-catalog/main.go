// Command batch-catalog demonstrates the GraphQL executor's built-in
// batch field resolution against the app/catalog fixture.
//
// It runs two card lists through one batch call, shows how a per-item
// failure nulls an entire non-null list while preserving the leaf error
// path, and shows that mutation root fields are serial barriers (batches
// never bridge two root fields). It exits nonzero if any expectation
// fails.
package main

import (
	"context"
	"fmt"
	"os"
	"reflect"
	"strings"

	"github.com/graphql-go/graphql"
	"github.com/graphql-go/graphql/app/catalog"
	"github.com/graphql-go/graphql/language/parser"
)

var failures int

func check(ok bool, format string, args ...interface{}) {
	if !ok {
		failures++
		fmt.Fprintf(os.Stderr, "FAIL: "+format+"\n", args...)
	}
}

func main() {
	fixture := "fixtures/catalog.json"
	if len(os.Args) > 1 {
		fixture = os.Args[1]
	}
	store, err := catalog.Load(fixture)
	if err != nil {
		fmt.Fprintln(os.Stderr, "load catalog:", err)
		os.Exit(1)
	}
	svc := catalog.New(store)

	// The original per-card entry point stays available as the
	// reference: one backend call per owner occurrence.
	perCardSchema, err := svc.Schema(nil, false, true)
	check(err == nil, "per-card schema: %v", err)
	perCard := svc.Run(context.Background(), perCardSchema,
		`{cards{primary:owner(tag:"first"){name}}}`, nil)
	check(len(perCard.Errors) == 0, "per-card errors: %v", perCard.Errors)
	check(len(store.Calls()) == len(store.Cards), "per-card makes one call per card: %d", len(store.Calls()))

	store2, err := catalog.Load(fixture)
	check(err == nil, "reload catalog: %v", err)
	svc = catalog.New(store2)

	var batchCalls [][]string
	ownerField := svc.OwnerField()
	ownerField.BatchResolve = func(ps []graphql.ResolveParams) ([]graphql.BatchResult, error) {
		ids := make([]string, len(ps))
		var paths []string
		for i, p := range ps {
			ids[i] = p.Source.(catalog.Card).OwnerID
			paths = append(paths, pathString(p.Info.Path))
		}
		batchCalls = append(batchCalls, paths)
		owners, err := svc.Store.OwnersByID(ids)
		if err != nil {
			return nil, err
		}
		out := make([]graphql.BatchResult, len(ps))
		for i, id := range ids {
			out[i].Value = owners[id]
		}
		return out, nil
	}
	schema, err := svc.Schema(ownerField, true, true)
	check(err == nil, "batch schema: %v", err)

	// One document selects the cards list twice under different aliases,
	// so both response objects' owners arrive in the same batch. A
	// shared Plan is planned once and reused.
	query := `{left:cards{id o:owner(tag:"first"){name}} right:cards{id o:owner(tag:"second"){name}}}`
	doc, err := parser.Parse(parser.ParseParams{Source: query})
	check(err == nil, "parse: %v", err)
	plan, err := graphql.PlanQuery(&schema, doc, "")
	check(err == nil, "plan: %v", err)
	result := graphql.ExecutePlan(plan, graphql.ExecuteParams{Schema: schema})
	check(len(result.Errors) == 0, "batch query errors: %v", result.Errors)
	check(len(batchCalls) == 1, "one batch call for both aliases: %v", batchCalls)
	if len(batchCalls) == 1 {
		check(len(batchCalls[0]) == 6, "batch contains six owner occurrences: %v", batchCalls[0])
	}
	check(len(store2.Calls()) == 1, "one backend call: %v", store2.Calls())

	data, _ := result.Data.(map[string]interface{})
	for _, alias := range []string{"left", "right"} {
		rows, _ := data[alias].([]interface{})
		check(len(rows) == 3, "%s rows: %v", alias, rows)
		for i, row := range rows {
			m := row.(map[string]interface{})
			check(m["id"] == fmt.Sprintf("c%d", i+1), "%s[%d] id: %v", alias, i, m)
			check(m["o"].(map[string]interface{})["name"] != nil, "%s[%d] name: %v", alias, i, m)
		}
	}
	fmt.Printf("BATCH_LOAD aliases=2 cards=3 calls=1 paths=%d names=%v\n", len(batchCalls[0]), ownerNames(data, "left"))

	// Error path: cards:[Card!], Card.owner:Owner!, Owner.name:String!.
	// The second card's name batch item fails, so `cards` becomes null
	// while `health` keeps its value; the error path is the original leaf.
	store3, err := catalog.Load(fixture)
	check(err == nil, "reload catalog: %v", err)
	svc = catalog.New(store3)
	ownerField = svc.OwnerField()
	ownerField.BatchResolve = func(ps []graphql.ResolveParams) ([]graphql.BatchResult, error) {
		owners, err := svc.Store.OwnersByID(ownerIDs(ps))
		if err != nil {
			return nil, err
		}
		out := make([]graphql.BatchResult, len(ps))
		for i, p := range ps {
			out[i].Value = owners[p.Source.(catalog.Card).OwnerID]
		}
		return out, nil
	}
	svc.OwnerType.AddFieldConfig("name", &graphql.Field{
		Type: graphql.NewNonNull(graphql.String),
		BatchResolve: func(ps []graphql.ResolveParams) ([]graphql.BatchResult, error) {
			out := make([]graphql.BatchResult, len(ps))
			for i, p := range ps {
				out[i].Value = p.Source.(catalog.Owner).Name
				if p.Source.(catalog.Owner).ID == "u2" {
					out[i].Error = fmt.Errorf("owner name unavailable")
				}
			}
			return out, nil
		},
	})
	errSchema, err := svc.Schema(ownerField, true, true)
	check(err == nil, "error schema: %v", err)
	nullResult := svc.Run(context.Background(), errSchema, `{health cards{owner{name}}}`, nil)
	check(len(nullResult.Errors) == 1, "one error: %v", nullResult.Errors)
	if len(nullResult.Errors) == 1 {
		check(reflect.DeepEqual(nullResult.Errors[0].Path, []interface{}{"cards", 1, "owner", "name"}),
			"leaf error path: %v", nullResult.Errors[0].Path)
	}
	nullData, _ := nullResult.Data.(map[string]interface{})
	check(nullData["health"] == "ok", "sibling root survives: %v", nullData)
	check(nullData["cards"] == nil, "non-null card list is nulled: %v", nullData)
	fmt.Printf("NULL_PROPAGATION path=%v cards=null health=%v\n", nullResult.Errors[0].Path, nullData["health"])

	// Mutation barrier: the two root fields each own one batch, in
	// document order, with no batching across roots. Batch calls are
	// traced at invocation time so the ordering is observable.
	store4, err := catalog.Load(fixture)
	check(err == nil, "reload catalog: %v", err)
	svc = catalog.New(store4)
	var trace []string
	var rootBatches [][]string
	barrierOwner := svc.OwnerField()
	barrierOwner.BatchResolve = func(ps []graphql.ResolveParams) ([]graphql.BatchResult, error) {
		trace = append(trace, fmt.Sprintf("batch(%d)", len(ps)))
		rootBatches = append(rootBatches, ownerIDs(ps))
		owners, err := svc.Store.OwnersByID(ownerIDs(ps))
		if err != nil {
			return nil, err
		}
		out := make([]graphql.BatchResult, len(ps))
		for i, p := range ps {
			out[i].Value = owners[p.Source.(catalog.Card).OwnerID]
		}
		return out, nil
	}
	mutSchema, err := svc.Schema(barrierOwner, true, true)
	check(err == nil, "mutation schema: %v", err)
	cardListType := mutSchema.QueryType().Fields()["cards"].Type
	rootField := func(name string) *graphql.Field {
		return &graphql.Field{
			Type: cardListType,
			Resolve: func(p graphql.ResolveParams) (interface{}, error) {
				trace = append(trace, name)
				return func() (interface{}, error) {
					trace = append(trace, name+":thunk")
					return svc.Store.Cards, nil
				}, nil
			},
		}
	}
	mutation := graphql.NewObject(graphql.ObjectConfig{
		Name: "Mutation",
		Fields: graphql.Fields{
			"first":  rootField("first"),
			"second": rootField("second"),
		},
	})
	mutationSchema, err := graphql.NewSchema(graphql.SchemaConfig{Query: mutSchema.QueryType(), Mutation: mutation})
	check(err == nil, "mutation schema build: %v", err)
	mutResult := graphql.Do(graphql.Params{
		Schema:        mutationSchema,
		RequestString: `mutation {first{owner{name}} second{owner{name}}}`,
	})
	check(len(mutResult.Errors) == 0, "mutation errors: %v", mutResult.Errors)
	// The first root's whole subtree settles before `second` starts, so
	// the trace interleaves one batch between the two root resolvers.
	check(reflect.DeepEqual(trace, []string{"first", "first:thunk", "batch(3)", "second", "second:thunk", "batch(3)"}),
		"root barrier: %v", trace)
	// Two separate backend calls, never one combined batch of six.
	check(len(svc.Store.Calls()) == 2, "one backend call per root subtree: %v", svc.Store.Calls())
	check(len(svc.Store.Calls()[0]) == 3 && len(svc.Store.Calls()[1]) == 3,
		"each batch has the three cards of its own root: %v", svc.Store.Calls())
	mutData, _ := mutResult.Data.(map[string]interface{})
	check(len(mutData) == 2, "both roots present: %v", mutData)
	fmt.Printf("MUTATION_BARRIER trace=%v batches=%d caliber=%v\n", trace, len(rootBatches), svc.Store.Calls())

	if failures > 0 {
		fmt.Fprintf(os.Stderr, "%d example checks failed\n", failures)
		os.Exit(1)
	}
	fmt.Println("BATCH_EXAMPLE_OK")
}

func ownerIDs(ps []graphql.ResolveParams) []string {
	ids := make([]string, len(ps))
	for i, p := range ps {
		ids[i] = p.Source.(catalog.Card).OwnerID
	}
	return ids
}

func ownerNames(data map[string]interface{}, alias string) []string {
	rows, _ := data[alias].([]interface{})
	names := make([]string, 0, len(rows))
	for _, row := range rows {
		if m, ok := row.(map[string]interface{}); ok {
			if o, ok := m["o"].(map[string]interface{}); ok {
				if n, ok := o["name"].(string); ok {
					names = append(names, n)
				}
			}
		}
	}
	return names
}

func pathString(p *graphql.ResponsePath) string {
	var keys []string
	for cur := p; cur != nil; cur = cur.Prev {
		keys = append([]string{fmt.Sprintf("%v", cur.Key)}, keys...)
	}
	return strings.Join(keys, ".")
}
