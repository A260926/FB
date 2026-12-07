package graphql_test

import (
	"context"
	"errors"
	"fmt"
	"reflect"
	"sort"
	"strings"
	"sync"
	"sync/atomic"
	"testing"

	"github.com/graphql-go/graphql"
	"github.com/graphql-go/graphql/language/ast"
	"github.com/graphql-go/graphql/language/parser"
	"github.com/graphql-go/graphql/task_support/taskcheck"
)

// ---------------------------------------------------------------------------
// Shared helpers
// ---------------------------------------------------------------------------

// batchTestLog records the batches invoked during one request so tests can
// assert grouping, ordering, input ordering and per-occurrence metadata.
type batchTestLog struct {
	mu      sync.Mutex
	batches []batchTestBatch
}

type batchTestBatch struct {
	label string
	paths []string
	args  []map[string]interface{}
	names []string
}

func (l *batchTestLog) record(label string, params []graphql.ResolveParams) {
	l.mu.Lock()
	defer l.mu.Unlock()
	b := batchTestBatch{label: label}
	for _, p := range params {
		b.paths = append(b.paths, pathString(p.Info.Path))
		b.args = append(b.args, p.Args)
		b.names = append(b.names, p.Info.FieldName)
	}
	l.batches = append(l.batches, b)
}

func (l *batchTestLog) snapshot() []batchTestBatch {
	l.mu.Lock()
	defer l.mu.Unlock()
	out := make([]batchTestBatch, len(l.batches))
	copy(out, l.batches)
	return out
}

func (l *batchTestLog) reset() {
	l.mu.Lock()
	defer l.mu.Unlock()
	l.batches = nil
}

func (l *batchTestLog) labels(label string) []batchTestBatch {
	var out []batchTestBatch
	for _, b := range l.snapshot() {
		if b.label == label {
			out = append(out, b)
		}
	}
	return out
}

func pathString(p *graphql.ResponsePath) string {
	if p == nil {
		return "<nil>"
	}
	var keys []string
	for cur := p; cur != nil; cur = cur.Prev {
		keys = append([]string{fmt.Sprintf("%v", cur.Key)}, keys...)
	}
	return strings.Join(keys, ".")
}

func resultPath(p []interface{}) string {
	parts := make([]string, len(p))
	for i, k := range p {
		parts[i] = fmt.Sprintf("%v", k)
	}
	return strings.Join(parts, ".")
}

// batchTestOwner batches every owner occurrence for cards in a fixture map.
// Cards are represented as their string IDs; the batch maps card -> owner.
type batchTestOwner struct {
	ids       map[string]string // card id -> owner id
	owners    map[string]string // owner id -> display name
	seen      *batchTestLog
	failOwner map[string]error // owner id -> per-item error
}

func newBatchTestOwner() *batchTestOwner {
	return &batchTestOwner{
		ids:    map[string]string{"c1": "u1", "c2": "u2", "c3": "u3"},
		owners: map[string]string{"u1": "Ada", "u2": "Lin", "u3": "Sam"},
		seen:   &batchTestLog{},
	}
}

func (o *batchTestOwner) ownerID(cardID string) string { return o.ids[cardID] }

func (o *batchTestOwner) field(typ graphql.Output) *graphql.Field {
	return &graphql.Field{
		Type: typ,
		Args: graphql.FieldConfigArgument{"tag": &graphql.ArgumentConfig{Type: graphql.String}},
		BatchResolve: func(ps []graphql.ResolveParams) ([]graphql.BatchResult, error) {
			o.seen.record("owner", ps)
			out := make([]graphql.BatchResult, len(ps))
			for i, p := range ps {
				cardID := p.Source.(string)
				ownerID := o.ids[cardID]
				if err, ok := o.failOwner[ownerID]; ok {
					out[i].Error = err
					continue
				}
				if _, ok := o.owners[ownerID]; !ok {
					out[i].Error = fmt.Errorf("owner %q missing", ownerID)
					continue
				}
				out[i].Value = ownerID
			}
			return out, nil
		},
	}
}

// batchNameField batches owner names keyed by owner ID.
func batchNameField(seen *batchTestLog, failName map[string]error) *graphql.Field {
	return &graphql.Field{
		Type: graphql.NewNonNull(graphql.String),
		BatchResolve: func(ps []graphql.ResolveParams) ([]graphql.BatchResult, error) {
			seen.record("name", ps)
			out := make([]graphql.BatchResult, len(ps))
			for i, p := range ps {
				ownerID := p.Source.(string)
				if err, ok := failName[ownerID]; ok {
					out[i].Error = err
					continue
				}
				out[i].Value = "name:" + ownerID
			}
			return out, nil
		},
	}
}

func ownerName(id string) string { return "name:" + id }

func parseDoc(c *taskcheck.C, query string) *ast.Document {
	doc, err := parser.Parse(parser.ParseParams{Source: query})
	c.Check(err == nil, "parse query: %v", err)
	return doc
}

// ---------------------------------------------------------------------------
// TestBatchWaves
// ---------------------------------------------------------------------------

func TestBatchWaves(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		testWavesGrouping(c)
		testWavesThunkParents(c)
		testWavesMutationBarrier(c)
	})
}

func testWavesGrouping(c *taskcheck.C) {
	// owner is batch-resolved with args. Selections exercise aliases,
	// a fragment spread, a merged duplicate selection, and variable
	// @include/@skip. A second field `primary` shares the same
	// BatchResolve function but is a different FieldDefinition, so it
	// must batch separately.
	seen := &batchTestLog{}
	owner := newBatchTestOwner()
	owner.seen = seen

	ownerType := graphql.NewObject(graphql.ObjectConfig{
		Name: "Owner",
		Fields: graphql.Fields{
			"id": &graphql.Field{Type: graphql.NewNonNull(graphql.ID), Resolve: func(p graphql.ResolveParams) (interface{}, error) { return p.Source, nil }},
			"name": &graphql.Field{
				Type: graphql.NewNonNull(graphql.String),
				Resolve: func(p graphql.ResolveParams) (interface{}, error) {
					seen.record("name-resolve", []graphql.ResolveParams{p})
					return ownerName(p.Source.(string)), nil
				},
			},
		},
	})
	ownerField := owner.field(graphql.NewNonNull(ownerType))

	cardType := graphql.NewObject(graphql.ObjectConfig{
		Name: "Card",
		Fields: graphql.Fields{
			"id":      &graphql.Field{Type: graphql.NewNonNull(graphql.ID), Resolve: func(p graphql.ResolveParams) (interface{}, error) { return p.Source, nil }},
			"owner":   ownerField,
			"primary": &graphql.Field{Type: graphql.NewNonNull(ownerType), Args: ownerField.Args, BatchResolve: ownerField.BatchResolve},
		},
	})
	cardsType := graphql.NewList(graphql.NewNonNull(cardType))
	queryType := graphql.NewObject(graphql.ObjectConfig{
		Name: "Query",
		Fields: graphql.Fields{
			"cards": &graphql.Field{
				Type: cardsType,
				Resolve: func(p graphql.ResolveParams) (interface{}, error) {
					return []string{"c1", "c2", "c3"}, nil
				},
			},
			"first": &graphql.Field{
				Type: cardsType,
				Resolve: func(p graphql.ResolveParams) (interface{}, error) {
					return []string{"c1"}, nil
				},
			},
		},
	})
	schema, err := graphql.NewSchema(graphql.SchemaConfig{Query: queryType})
	c.Check(err == nil, "schema build: %v", err)

	query := `
		query W($show: Boolean!) {
			cards {
				id
				...Frag
				a: owner(tag: "first") { name }
				b: owner(tag: "second") { id }
				primary(tag: "third") { id }
			}
			first { owner(tag: "fourth") { id } }
		}
		fragment Frag on Card {
			owner(tag: "fifth") { id }
			c: owner @include(if: $show) { id }
			hidden: owner @skip(if: true) { id }
		}
	`
	doc := parseDoc(c, query)
	plan, err := graphql.PlanQuery(&schema, doc, "")
	c.Check(err == nil, "PlanQuery: %v", err)

	for _, show := range []bool{true, false} {
		seen.reset()
		result := graphql.ExecutePlan(plan, graphql.ExecuteParams{
			Schema: schema,
			Args:   map[string]interface{}{"show": show},
		})
		c.Check(len(result.Errors) == 0, "show=%v errors: %v", show, result.Errors)

		// Layer 2 groups by concrete FieldDefinition identity. For each
		// card in response-tree order, the owner definition collects the
		// fragment's owner (merge position), the gated alias c, then the
		// explicit aliases a and b; first.owner follows after all cards.
		// The primary definition collects only its three occurrences.
		wantOwner := func(withC bool) []string {
			paths := []string{}
			for i := 0; i < 3; i++ {
				paths = append(paths, fmt.Sprintf("cards.%d.owner", i))
				if withC {
					paths = append(paths, fmt.Sprintf("cards.%d.c", i))
				}
				paths = append(paths, fmt.Sprintf("cards.%d.a", i), fmt.Sprintf("cards.%d.b", i))
			}
			return append(paths, "first.0.owner")
		}

		ownerBatches := seen.labels("owner")
		// Split the two groups by size: primary always has exactly three
		// occurrences, the owner definition has more.
		var ownerBatch, primaryBatch *batchTestBatch
		for i := range ownerBatches {
			switch {
			case len(ownerBatches[i].paths) == 3:
				primaryBatch = &ownerBatches[i]
			default:
				ownerBatch = &ownerBatches[i]
			}
		}
		c.Check(ownerBatch != nil, "show=%v: grouped owner batch missing: %v", show, ownerBatches)
		c.Check(primaryBatch != nil, "show=%v: primary batch missing: %v", show, ownerBatches)
		if ownerBatch != nil {
			c.Check(reflect.DeepEqual(ownerBatch.paths, wantOwner(show)), "owner group order: got %v want %v", ownerBatch.paths, wantOwner(show))
			c.Check(ownerBatch.names[0] == "owner", "field name preserved: %v", ownerBatch.names)
		}
		if primaryBatch != nil {
			c.Check(reflect.DeepEqual(primaryBatch.paths, []string{"cards.0.primary", "cards.1.primary", "cards.2.primary"}),
				"primary is its own group: %v", primaryBatch.paths)
			c.Check(primaryBatch.names[0] == "primary", "primary field name: %v", primaryBatch.names)
			for _, a := range primaryBatch.args {
				c.Check(a["tag"] == "third", "primary args: %v", a)
			}
		}
		// Per-occurrence args: each alias keeps its own coerced tag.
		if ownerBatch != nil {
			wantTags := map[string]string{
				"cards.0.a": "first", "cards.0.owner": "fifth", "cards.0.b": "second",
				"first.0.owner": "fourth",
			}
			for i, path := range ownerBatch.paths {
				if tag, ok := wantTags[path]; ok {
					c.Check(ownerBatch.args[i]["tag"] == tag, "args for %s: %v", path, ownerBatch.args[i])
				}
			}
		}
		// The hidden alias is excluded by a constant @skip and never
		// reaches the batch.
		for _, b := range ownerBatches {
			for _, p := range b.paths {
				c.Check(!strings.Contains(p, "hidden"), "skipped field not batched: %v", p)
			}
		}
		// Normal resolver: called once per occurrence, never batched.
		for _, b := range seen.labels("name-resolve") {
			c.Check(len(b.paths) == 1, "normal resolver per occurrence: %v", b.paths)
		}

		data, _ := result.Data.(map[string]interface{})
		rows, _ := data["cards"].([]interface{})
		c.Check(len(rows) == 3, "cards length: %v", rows)
		for i, row := range rows {
			m := row.(map[string]interface{})
			cardID := fmt.Sprintf("c%d", i+1)
			want := ownerName(owner.ownerID(cardID))
			c.Check(m["id"] == cardID, "card id: %v", m)
			c.Check(m["a"].(map[string]interface{})["name"] == want, "alias name: %v", m)
			c.Check(m["b"].(map[string]interface{})["id"] == owner.ownerID(cardID), "alias id: %v", m)
			c.Check(m["primary"].(map[string]interface{})["id"] == owner.ownerID(cardID), "primary id: %v", m)
			c.Check(m["owner"].(map[string]interface{})["id"] == owner.ownerID(cardID), "fragment owner id: %v", m)
			if show {
				c.Check(m["c"].(map[string]interface{})["id"] == owner.ownerID(cardID), "include alias: %v", m)
			} else {
				_, exists := m["c"]
				c.Check(!exists, "excluded alias absent: %v", m)
			}
			_, exists := m["hidden"]
			c.Check(!exists, "skipped alias absent: %v", m)
		}
	}
}

func testWavesThunkParents(c *taskcheck.C) {
	// A normal resolver returning a thunk reveals list parents late. The
	// owner batch must still collect every card from that list, and the
	// child layer must not start until all of those parents are known.
	seen := &batchTestLog{}
	owner := newBatchTestOwner()
	owner.seen = seen
	ownerType := graphql.NewObject(graphql.ObjectConfig{
		Name: "Owner",
		Fields: graphql.Fields{
			"name": batchNameField(seen, nil),
		},
	})
	ownerField := owner.field(graphql.NewNonNull(ownerType))
	cardType := graphql.NewObject(graphql.ObjectConfig{
		Name: "Card",
		Fields: graphql.Fields{
			"id":    &graphql.Field{Type: graphql.NewNonNull(graphql.ID), Resolve: func(p graphql.ResolveParams) (interface{}, error) { return p.Source, nil }},
			"owner": ownerField,
		},
	})
	cardsType := graphql.NewList(graphql.NewNonNull(cardType))
	var thunksRun int32
	queryType := graphql.NewObject(graphql.ObjectConfig{
		Name: "Query",
		Fields: graphql.Fields{
			"cards": &graphql.Field{
				Type: cardsType,
				Resolve: func(p graphql.ResolveParams) (interface{}, error) {
					return func() (interface{}, error) {
						atomic.AddInt32(&thunksRun, 1)
						return []string{"c1", "c2", "c3"}, nil
					}, nil
				},
			},
			"health": &graphql.Field{Type: graphql.String, Resolve: func(graphql.ResolveParams) (interface{}, error) { return "ok", nil }},
		},
	})
	schema, err := graphql.NewSchema(graphql.SchemaConfig{Query: queryType})
	c.Check(err == nil, "schema: %v", err)
	result := graphql.Do(graphql.Params{Schema: schema, RequestString: `{health cards{id owner{name}}}`})
	c.Check(len(result.Errors) == 0, "errors: %v", result.Errors)
	c.Check(atomic.LoadInt32(&thunksRun) == 1, "thunk resolved once: %d", thunksRun)
	ownerBatches := seen.labels("owner")
	c.Check(len(ownerBatches) == 1, "one owner batch: %v", ownerBatches)
	if len(ownerBatches) == 1 {
		c.Check(reflect.DeepEqual(ownerBatches[0].paths, []string{"cards.0.owner", "cards.1.owner", "cards.2.owner"}),
			"thunk-revealed parents all batched: %v", ownerBatches[0].paths)
	}
	data := result.Data.(map[string]interface{})
	c.Check(data["health"] == "ok", "sibling root field: %v", data)
	rows := data["cards"].([]interface{})
	c.Check(len(rows) == 3, "three rows: %v", rows)
	for i, row := range rows {
		m := row.(map[string]interface{})
		c.Check(m["owner"].(map[string]interface{})["name"] == ownerName(owner.ownerID(fmt.Sprintf("c%d", i+1))), "name: %v", m)
	}
}

func testWavesMutationBarrier(c *taskcheck.C) {
	// Each root field must fully settle — resolver, thunk, nested
	// batches — before the next root resolver is invoked. No batching
	// across root fields.
	seen := &batchTestLog{}
	owner := newBatchTestOwner()
	owner.seen = seen
	ownerType := graphql.NewObject(graphql.ObjectConfig{
		Name: "Owner",
		Fields: graphql.Fields{
			"name": batchNameField(seen, nil),
		},
	})
	ownerField := owner.field(graphql.NewNonNull(ownerType))
	cardType := graphql.NewObject(graphql.ObjectConfig{
		Name: "Card",
		Fields: graphql.Fields{
			"owner": ownerField,
		},
	})
	cardsType := graphql.NewList(graphql.NewNonNull(cardType))
	var mu sync.Mutex
	var trace []string
	rootField := func(name string) *graphql.Field {
		return &graphql.Field{
			Type: cardsType,
			Resolve: func(p graphql.ResolveParams) (interface{}, error) {
				mu.Lock()
				trace = append(trace, name)
				mu.Unlock()
				return func() (interface{}, error) {
					mu.Lock()
					trace = append(trace, name+":thunk")
					mu.Unlock()
					return []string{"c1", "c2"}, nil
				}, nil
			},
		}
	}
	schema, err := graphql.NewSchema(graphql.SchemaConfig{
		Query: graphql.NewObject(graphql.ObjectConfig{
			Name:   "Query",
			Fields: graphql.Fields{"noop": &graphql.Field{Type: graphql.String}},
		}),
		Mutation: graphql.NewObject(graphql.ObjectConfig{
			Name: "Mutation",
			Fields: graphql.Fields{
				"first":  rootField("first"),
				"second": rootField("second"),
			},
		}),
	})
	c.Check(err == nil, "schema: %v", err)
	result := graphql.Do(graphql.Params{
		Schema:        schema,
		RequestString: `mutation {first{owner{name}} second{owner{name}}}`,
	})
	c.Check(len(result.Errors) == 0, "errors: %v", result.Errors)
	c.Check(reflect.DeepEqual(trace, []string{"first", "first:thunk", "second", "second:thunk"}),
		"mutation root barrier: %v", trace)
	ownerBatches := seen.labels("owner")
	nameBatches := seen.labels("name")
	c.Check(len(ownerBatches) == 2, "one owner batch per root subtree: %v", ownerBatches)
	c.Check(len(nameBatches) == 2, "one name batch per root subtree: %v", nameBatches)
	if len(ownerBatches) == 2 {
		c.Check(reflect.DeepEqual(ownerBatches[0].paths, []string{"first.0.owner", "first.1.owner"}),
			"first subtree paths: %v", ownerBatches[0].paths)
		c.Check(reflect.DeepEqual(ownerBatches[1].paths, []string{"second.0.owner", "second.1.owner"}),
			"second subtree paths: %v", ownerBatches[1].paths)
	}
	data := result.Data.(map[string]interface{})
	c.Check(len(data) == 2, "both mutation roots present: %v", data)
	for _, root := range []string{"first", "second"} {
		rows := data[root].([]interface{})
		c.Check(len(rows) == 2, "%s rows: %v", root, rows)
	}
}

// ---------------------------------------------------------------------------
// TestBatchNulls
// ---------------------------------------------------------------------------

func TestBatchNulls(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		testNullsWholeBatch(c)
		testNullsItemErrorNonNullOwner(c)
		testNullsItemErrorNullableOwner(c)
		testNullsListWrapping(c)
	})
}

func testNullsWholeBatch(c *taskcheck.C) {
	for _, kind := range []string{"global", "mismatch"} {
		seen := &batchTestLog{}
		ownerSeen := &batchTestLog{}
		ownerType := graphql.NewObject(graphql.ObjectConfig{
			Name: "Owner",
			Fields: graphql.Fields{
				"name": &graphql.Field{
					Type: graphql.String,
					Resolve: func(p graphql.ResolveParams) (interface{}, error) {
						ownerSeen.record("name-resolve", []graphql.ResolveParams{p})
						return ownerName(p.Source.(string)), nil
					},
				},
			},
		})
		ownerField := &graphql.Field{
			Type: ownerType,
			BatchResolve: func(ps []graphql.ResolveParams) ([]graphql.BatchResult, error) {
				seen.record("owner", ps)
				if kind == "global" {
					return nil, errors.New("batch backend unavailable")
				}
				return []graphql.BatchResult{}, nil
			},
		}
		cardType := graphql.NewObject(graphql.ObjectConfig{
			Name:   "Card",
			Fields: graphql.Fields{"owner": ownerField},
		})
		queryType := graphql.NewObject(graphql.ObjectConfig{
			Name: "Query",
			Fields: graphql.Fields{
				"health": &graphql.Field{Type: graphql.String, Resolve: func(graphql.ResolveParams) (interface{}, error) { return "ok", nil }},
				"cards": &graphql.Field{
					Type: graphql.NewNonNull(graphql.NewList(graphql.NewNonNull(cardType))),
					Resolve: func(graphql.ResolveParams) (interface{}, error) {
						return []string{"c1", "c2", "c3"}, nil
					},
				},
			},
		})
		schema, err := graphql.NewSchema(graphql.SchemaConfig{Query: queryType})
		c.Check(err == nil, "schema: %v", err)
		result := graphql.Do(graphql.Params{Schema: schema, RequestString: `{health cards{owner{name}}}`})
		c.Check(len(result.Errors) == 3, "%s: one error per occurrence: %v", kind, result.Errors)
		var paths []string
		for _, e := range result.Errors {
			paths = append(paths, resultPath(e.Path))
			if kind == "mismatch" {
				c.Check(strings.Contains(e.Message, "batch result count mismatch"), "mismatch message: %q", e.Message)
			}
		}
		sort.Strings(paths)
		c.Check(reflect.DeepEqual(paths, []string{"cards.0.owner", "cards.1.owner", "cards.2.owner"}),
			"%s paths: %v", kind, paths)
		data := result.Data.(map[string]interface{})
		c.Check(data["health"] == "ok", "sibling root field unaffected: %v", data)
		rows := data["cards"].([]interface{})
		for i := range rows {
			c.Check(rows[i].(map[string]interface{})["owner"] == nil, "row %d owner null: %v", i, rows)
		}
		c.Check(len(seen.snapshot()) == 1, "one owner batch: %v", seen.snapshot())
		c.Check(len(ownerSeen.snapshot()) == 0, "nulled owner subtrees launch no child work: %v", ownerSeen.snapshot())
	}
}

func testNullsItemErrorNonNullOwner(c *taskcheck.C) {
	// cards:[Card!], Card.owner:Owner!, Owner.name:String!. The second
	// card's name batch item fails: the leaf error path is preserved and
	// cards is nulled whole. Other root fields continue.
	schema, seen := buildNullsSchema(c, true,
		nil,
		map[string]error{"u2": errors.New("owner name unavailable")},
		false)
	result := graphql.Do(graphql.Params{Schema: schema, RequestString: `{health cards{owner{name}}}`})
	c.Check(len(result.Errors) == 1, "single error: %v", result.Errors)
	if len(result.Errors) == 1 {
		c.Check(reflect.DeepEqual(result.Errors[0].Path, []interface{}{"cards", 1, "owner", "name"}),
			"leaf error path preserved: %v", result.Errors[0].Path)
	}
	data, _ := result.Data.(map[string]interface{})
	c.Check(data != nil, "other root fields keep the payload: %v", result.Data)
	c.Check(data["cards"] == nil, "cards:[Card!] with Owner! nulls the list: %v", data)
	c.Check(data["health"] == "ok", "sibling root field continues: %v", data)
	c.Check(len(seen.labels("name")) == 1, "name batches: %v", seen.labels("name"))
	if len(seen.labels("name")) == 1 {
		c.Check(len(seen.labels("name")[0].paths) == 3, "name batch still got all three inputs: %v", seen.labels("name")[0])
	}
}

func testNullsItemErrorNullableOwner(c *taskcheck.C) {
	// cards:[Card!], Card.owner nullable, Owner.name:String!. The second
	// card's name fails: only that card's owner is null; siblings keep
	// their owners and the payload survives.
	schema, seen := buildNullsSchema(c, true,
		nil,
		map[string]error{"u2": errors.New("owner name unavailable")},
		true)
	result := graphql.Do(graphql.Params{Schema: schema, RequestString: `{health cards{owner{name}}}`})
	c.Check(len(result.Errors) == 1, "single error: %v", result.Errors)
	if len(result.Errors) == 1 {
		c.Check(reflect.DeepEqual(result.Errors[0].Path, []interface{}{"cards", 1, "owner", "name"}),
			"leaf path: %v", result.Errors[0].Path)
	}
	data := result.Data.(map[string]interface{})
	c.Check(data["health"] == "ok", "sibling root continues: %v", data)
	rows := data["cards"].([]interface{})
	c.Check(len(rows) == 3, "three cards: %v", rows)
	c.Check(rows[1].(map[string]interface{})["owner"] == nil, "second owner null: %v", rows[1])
	for _, i := range []int{0, 2} {
		c.Check(rows[i].(map[string]interface{})["owner"].(map[string]interface{})["name"] ==
			ownerName([]string{"u1", "u3"}[i/2]), "sibling owner survives at %d: %v", i, rows[i])
	}
	// The name batch for row 1 must not be dropped; siblings in the same
	// batch are unaffected.
	names := seen.labels("name")
	c.Check(len(names) == 1, "one name batch: %v", names)
	if len(names) == 1 {
		c.Check(len(names[0].paths) == 3, "all three inputs batched: %v", names[0].paths)
	}
}

func testNullsListWrapping(c *taskcheck.C) {
	// cards:[Card]! and per-item name error: only the second element
	// becomes null; siblings and other roots survive.
	schema, seen := buildNullsSchema(c, false,
		nil,
		map[string]error{"u2": errors.New("owner name unavailable")},
		false)
	result := graphql.Do(graphql.Params{Schema: schema, RequestString: `{health cards{owner{name}}}`})
	c.Check(len(result.Errors) == 1, "single error: %v", result.Errors)
	if len(result.Errors) == 1 {
		c.Check(reflect.DeepEqual(result.Errors[0].Path, []interface{}{"cards", 1, "owner", "name"}),
			"leaf error path: %v", result.Errors[0].Path)
	}
	data := result.Data.(map[string]interface{})
	c.Check(data["health"] == "ok", "sibling root continues: %v", data)
	rows := data["cards"].([]interface{})
	c.Check(len(rows) == 3, "three rows: %v", rows)
	c.Check(rows[1] == nil, "second row null: %v", rows)
	c.Check(rows[0] != nil && rows[2] != nil, "siblings survive: %v", rows)
	if rows[0] != nil && rows[2] != nil {
		c.Check(rows[0].(map[string]interface{})["owner"].(map[string]interface{})["name"] == ownerName("u1"), "row0 name: %v", rows[0])
		c.Check(rows[2].(map[string]interface{})["owner"].(map[string]interface{})["name"] == ownerName("u3"), "row2 name: %v", rows[2])
	}
	names := seen.labels("name")
	if len(names) == 1 {
		c.Check(len(names[0].paths) == 3, "all three inputs batched: %v", names[0].paths)
	}
}

func buildNullsSchema(c *taskcheck.C, listOfNonNull bool, failOwner, failName map[string]error, ownerNullable bool) (graphql.Schema, *batchTestLog) {
	seen := &batchTestLog{}
	owner := newBatchTestOwner()
	owner.seen = seen
	owner.failOwner = failOwner
	ownerType := graphql.NewObject(graphql.ObjectConfig{
		Name: "Owner",
		Fields: graphql.Fields{
			"name": batchNameField(seen, failName),
		},
	})
	var ownerOut graphql.Output = graphql.NewNonNull(ownerType)
	if ownerNullable {
		ownerOut = ownerType
	}
	ownerField := owner.field(ownerOut)
	cardType := graphql.NewObject(graphql.ObjectConfig{
		Name:   "Card",
		Fields: graphql.Fields{"owner": ownerField},
	})
	var cardsType graphql.Output
	if listOfNonNull {
		cardsType = graphql.NewList(graphql.NewNonNull(cardType))
	} else {
		cardsType = graphql.NewNonNull(graphql.NewList(cardType))
	}
	queryType := graphql.NewObject(graphql.ObjectConfig{
		Name: "Query",
		Fields: graphql.Fields{
			"health": &graphql.Field{Type: graphql.String, Resolve: func(graphql.ResolveParams) (interface{}, error) { return "ok", nil }},
			"cards": &graphql.Field{
				Type: cardsType,
				Resolve: func(graphql.ResolveParams) (interface{}, error) {
					return []string{"c1", "c2", "c3"}, nil
				},
			},
		},
	})
	schema, err := graphql.NewSchema(graphql.SchemaConfig{Query: queryType})
	c.Check(err == nil, "schema: %v", err)
	return schema, seen
}

// ---------------------------------------------------------------------------
// TestBatchIsolation
// ---------------------------------------------------------------------------

func TestBatchIsolation(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		testIsolationConcurrentPlan(c)
		testIsolationDefinitionIdentity(c)
	})
}

func testIsolationConcurrentPlan(c *taskcheck.C) {
	// One shared Plan executed concurrently must not share per-request
	// batch state: each request sees its own batches, inputs and data.
	var mu sync.Mutex
	calls := map[int][]string{}
	owner := &graphql.Field{
		Type: graphql.NewObject(graphql.ObjectConfig{
			Name: "Owner",
			Fields: graphql.Fields{
				"name": &graphql.Field{Type: graphql.String, Resolve: func(p graphql.ResolveParams) (interface{}, error) {
					id := p.Context.Value("id").(int)
					mu.Lock()
					calls[id] = append(calls[id], "name:"+p.Source.(string))
					mu.Unlock()
					return p.Source.(string), nil
				}},
			},
		}),
		BatchResolve: func(ps []graphql.ResolveParams) ([]graphql.BatchResult, error) {
			id := ps[0].Context.Value("id").(int)
			mu.Lock()
			calls[id] = append(calls[id], "owner")
			mu.Unlock()
			out := make([]graphql.BatchResult, len(ps))
			for i, p := range ps {
				out[i].Value = p.Source.(string)
			}
			return out, nil
		},
	}
	cardType := graphql.NewObject(graphql.ObjectConfig{
		Name:   "Card",
		Fields: graphql.Fields{"owner": owner},
	})
	queryType := graphql.NewObject(graphql.ObjectConfig{
		Name: "Query",
		Fields: graphql.Fields{
			"cards": &graphql.Field{
				Type: graphql.NewList(cardType),
				Resolve: func(p graphql.ResolveParams) (interface{}, error) {
					id := p.Context.Value("id").(int)
					return []string{fmt.Sprintf("%d-a", id), fmt.Sprintf("%d-b", id)}, nil
				},
			},
		},
	})
	schema, err := graphql.NewSchema(graphql.SchemaConfig{Query: queryType})
	c.Check(err == nil, "schema: %v", err)
	doc := parseDoc(c, `{cards{owner{name}}}`)
	plan, err := graphql.PlanQuery(&schema, doc, "")
	c.Check(err == nil, "plan: %v", err)

	const requests = 8
	var wg sync.WaitGroup
	results := make([]*graphql.Result, requests)
	for i := 0; i < requests; i++ {
		wg.Add(1)
		go func(id int) {
			defer wg.Done()
			results[id] = graphql.ExecutePlan(plan, graphql.ExecuteParams{
				Schema:  schema,
				Context: context.WithValue(context.Background(), "id", id),
			})
		}(i)
	}
	wg.Wait()
	for i, result := range results {
		c.Check(result != nil, "request %d ran", i)
		if result == nil {
			continue
		}
		c.Check(len(result.Errors) == 0, "request %d errors: %v", i, result.Errors)
		rows := result.Data.(map[string]interface{})["cards"].([]interface{})
		c.Check(len(rows) == 2, "request %d rows: %v", i, rows)
		for j, row := range rows {
			want := fmt.Sprintf("%d-%s", i, []string{"a", "b"}[j])
			m := row.(map[string]interface{})
			c.Check(m["owner"].(map[string]interface{})["name"] == want,
				"request %d row %d isolated data: %v", i, j, m)
		}
		mu.Lock()
		c.Check(reflect.DeepEqual(calls[i], []string{"owner", "name:" + fmt.Sprintf("%d-a", i), "name:" + fmt.Sprintf("%d-b", i)}),
			"request %d isolated batches: %v", i, calls[i])
		mu.Unlock()
	}
}

func testIsolationDefinitionIdentity(c *taskcheck.C) {
	// Two object types with same-named BatchResolve fields are distinct
	// FieldDefinitions and must not be merged. A merge fragment must
	// contribute one response occurrence, not one per spread.
	var mu sync.Mutex
	calls := map[string][]string{}
	makeField := func(label string) *graphql.Field {
		return &graphql.Field{
			Type: graphql.NewNonNull(graphql.String),
			BatchResolve: func(ps []graphql.ResolveParams) ([]graphql.BatchResult, error) {
				mu.Lock()
				for _, p := range ps {
					calls[label] = append(calls[label], pathString(p.Info.Path))
				}
				mu.Unlock()
				out := make([]graphql.BatchResult, len(ps))
				for i := range ps {
					out[i].Value = label
				}
				return out, nil
			},
		}
	}
	typeA := graphql.NewObject(graphql.ObjectConfig{
		Name:   "TypeA",
		Fields: graphql.Fields{"value": makeField("A")},
	})
	typeB := graphql.NewObject(graphql.ObjectConfig{
		Name:   "TypeB",
		Fields: graphql.Fields{"value": makeField("B")},
	})
	queryType := graphql.NewObject(graphql.ObjectConfig{
		Name: "Query",
		Fields: graphql.Fields{
			"a": &graphql.Field{Type: typeA, Resolve: func(graphql.ResolveParams) (interface{}, error) { return "a", nil }},
			"b": &graphql.Field{Type: typeB, Resolve: func(graphql.ResolveParams) (interface{}, error) { return "b", nil }},
		},
	})
	schema, err := graphql.NewSchema(graphql.SchemaConfig{Query: queryType})
	c.Check(err == nil, "schema: %v", err)
	result := graphql.Do(graphql.Params{
		Schema:        schema,
		RequestString: `{a{...X ...Y} b{value}} fragment X on TypeA {value} fragment Y on TypeA {value}`,
	})
	c.Check(len(result.Errors) == 0, "errors: %v", result.Errors)
	data := result.Data.(map[string]interface{})
	c.Check(data["a"].(map[string]interface{})["value"] == "A", "type A data: %v", data)
	c.Check(data["b"].(map[string]interface{})["value"] == "B", "type B data: %v", data)
	mu.Lock()
	defer mu.Unlock()
	c.Check(reflect.DeepEqual(calls["A"], []string{"a.value"}), "type A: one merged occurrence: %v", calls["A"])
	c.Check(reflect.DeepEqual(calls["B"], []string{"b.value"}), "type B: one occurrence: %v", calls["B"])
}
