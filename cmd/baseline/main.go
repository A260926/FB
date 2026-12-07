package main

import (
	"bytes"
	"encoding/json"
	"fmt"
	"github.com/graphql-go/graphql/app/catalog"
	"net/http/httptest"
	"reflect"
)

func must(ok bool, v interface{}) {
	if !ok {
		panic(v)
	}
}
func main() {
	for _, thunk := range []bool{false, true} {
		store, err := catalog.Load("fixtures/catalog.json")
		must(err == nil, err)
		svc := catalog.New(store)
		schema, err := svc.Schema(nil, thunk, true)
		must(err == nil, err)
		body, err := json.Marshal(map[string]interface{}{"query": catalog.Query, "variables": map[string]interface{}{"more": true}})
		must(err == nil, err)
		rec := httptest.NewRecorder()
		svc.Handler(schema).ServeHTTP(rec, httptest.NewRequest("POST", "/graphql", bytes.NewReader(body)))
		must(rec.Code == 200, rec.Code)
		var got map[string]interface{}
		err = json.Unmarshal(rec.Body.Bytes(), &got)
		must(err == nil, err)
		must(got["errors"] == nil, got)
		expected := map[string]interface{}{"health": "ok", "cards": []interface{}{
			map[string]interface{}{"id": "c1", "primary": map[string]interface{}{"name": "Ada"}, "secondary": map[string]interface{}{"name": "Ada"}},
			map[string]interface{}{"id": "c2", "primary": map[string]interface{}{"name": "Lin"}, "secondary": map[string]interface{}{"name": "Lin"}},
			map[string]interface{}{"id": "c3", "primary": map[string]interface{}{"name": "Ada"}, "secondary": map[string]interface{}{"name": "Ada"}},
		}}
		must(reflect.DeepEqual(got["data"], expected), got)
		must(len(store.Calls()) == 6, store.Calls())
		for _, ids := range store.Calls() {
			must(len(ids) == 1, ids)
		}
		fmt.Printf("BASELINE thunk=%t http=200 cards=3 owner_calls=6 names=Ada,Lin,Ada aliases=2\n", thunk)
	}
}
