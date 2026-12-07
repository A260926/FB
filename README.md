# graphql [![CircleCI](https://circleci.com/gh/graphql-go/graphql/tree/master.svg?style=svg)](https://circleci.com/gh/graphql-go/graphql/tree/master) [![Go Reference](https://pkg.go.dev/badge/github.com/graphql-go/graphql.svg)](https://pkg.go.dev/github.com/graphql-go/graphql) [![Coverage Status](https://coveralls.io/repos/github/graphql-go/graphql/badge.svg?branch=master)](https://coveralls.io/github/graphql-go/graphql?branch=master) [![Join the chat at https://gitter.im/graphql-go/graphql](https://badges.gitter.im/Join%20Chat.svg)](https://gitter.im/graphql-go/graphql?utm_source=badge&utm_medium=badge&utm_campaign=pr-badge&utm_content=badge)

An implementation of GraphQL in Go. Follows the official reference implementation [`graphql-js`](https://github.com/graphql/graphql-js).

Supports: queries, mutations & subscriptions.

### Documentation

godoc: https://pkg.go.dev/github.com/graphql-go/graphql

### Contribute Back

Friendly reminder links are available in case you would like to contribute back into our commitment with Go and open-source.

| Author        |  PayPal Link  |
|:-------------:|:-------------:|
| [Hafiz Ismail](https://github.com/sogko) | Not available yet. |
| [Chris Ramón](https://github.com/chris-ramon) | https://www.paypal.com/donate/?hosted_button_id=WHUQQYEMTRQBJ |

### Getting Started

To install the library, run:
```bash
go get github.com/graphql-go/graphql
```

The following is a simple example which defines a schema with a single `hello` string-type field and a `Resolve` method which returns the string `world`. A GraphQL query is performed against this schema with the resulting output printed in JSON format.

```go
package main

import (
	"encoding/json"
	"fmt"
	"log"

	"github.com/graphql-go/graphql"
)

func main() {
	// Schema
	fields := graphql.Fields{
		"hello": &graphql.Field{
			Type: graphql.String,
			Resolve: func(p graphql.ResolveParams) (interface{}, error) {
				return "world", nil
			},
		},
	}
	rootQuery := graphql.ObjectConfig{Name: "RootQuery", Fields: fields}
	schemaConfig := graphql.SchemaConfig{Query: graphql.NewObject(rootQuery)}
	schema, err := graphql.NewSchema(schemaConfig)
	if err != nil {
		log.Fatalf("failed to create new schema, error: %v", err)
	}

	// Query
	query := `
		{
			hello
		}
	`
	params := graphql.Params{Schema: schema, RequestString: query}
	r := graphql.Do(params)
	if len(r.Errors) > 0 {
		log.Fatalf("failed to execute graphql operation, errors: %+v", r.Errors)
	}
	rJSON, _ := json.Marshal(r)
	fmt.Printf("%s \n", rJSON) // {"data":{"hello":"world"}}
}
```
For more complex examples, refer to the [examples/](https://github.com/graphql-go/graphql/tree/master/examples/) directory and [graphql_test.go](https://github.com/graphql-go/graphql/blob/master/graphql_test.go).

### OneOf Input Objects

A lookup argument is often "identify the record by number **or** by email". The
GraphQL September 2025 [OneOf Input Objects](https://spec.graphql.org/draft/#sec-OneOf-Input-Objects)
rule lets the schema express that choice directly instead of checking it inside
every resolver. Define an input object with `IsOneOf: true`:

```go
Choice := graphql.NewInputObject(graphql.InputObjectConfig{
    Name:    "Choice",
    IsOneOf: true,
    Fields: graphql.InputObjectConfigFieldMap{
        "email": &graphql.InputObjectFieldConfig{Type: graphql.String},
        "id":    &graphql.InputObjectFieldConfig{Type: graphql.ID},
    },
})

schema, err := graphql.NewSchema(graphql.SchemaConfig{
    Query: graphql.NewObject(graphql.ObjectConfig{
        Name: "Query",
        Fields: graphql.Fields{
            "find": &graphql.Field{
                Type: graphql.String,
                Args: graphql.FieldConfigArgument{
                    "by": &graphql.ArgumentConfig{Type: Choice},
                },
                Resolve: func(p graphql.ResolveParams) (interface{}, error) {
                    by := p.Args["by"].(map[string]interface{})
                    // Exactly one non-null member is guaranteed here.
                    if email, ok := by["email"].(string); ok {
                        return lookupByEmail(email), nil
                    }
                    return lookupByID(by["id"]), nil
                },
            },
        },
    }),
})
```

The engine enforces the rules in the type system and execution chain (no query
pre-processor or resolver wrapper needed):

- **Schema construction** rejects an invalid OneOf type with an error naming the
  type and field: every member must be nullable (`String`, not `String!`), and no
  member may declare a default value. Field maps supplied directly or through an
  `InputObjectConfigFieldMapThunk` are both checked once the thunk is evaluated.
- **Requests** must provide exactly one key whose value is non-null; all other
  keys must be omitted. `{ email: "a" }` is valid; `{}`, `{ email: null }` and
  `{ email: "a", id: "42" }` are rejected. `0`, `false` and `""` are valid
  non-null values and are still checked against the member's own scalar type.
  The structural check runs on the actually provided fields before coercion, so
  nulls being dropped, defaults being filled or a custom scalar returning nil
  cannot make an invalid request look valid.
- The rules apply to query literals, values passed in `VariableValues` maps,
  variable default values, and OneOf objects nested inside ordinary input
  objects and lists. Errors identify the OneOf type, field and nested list path,
  and invalid requests never reach the resolver.
- A variable referenced **directly as a OneOf member value** must be declared
  non-null (for example `$e: String!`); a default does not relax this —
  `query($e: String = "a") { find(by: { email: $e }) }` is rejected. A variable
  holding the whole OneOf object follows its outer position as usual, so
  `query($v: Choice) { find(by: $v) }` is allowed.
- Introspection exposes `__Type.isOneOf`: `true` for OneOf input objects,
  `false` for ordinary input objects and `null` for other types. It agrees with
  `InputObject.IsOneOf()`.

To distinguish "no default declared" from an explicit default of `null`,
`InputObjectFieldConfig` has `DefaultValueSet bool`: set it to `true` when
`DefaultValue` was explicitly provided, including `DefaultValue: nil`. A
non-nil `DefaultValue` always counts as set. This metadata only supplements the
type system; ordinary (non-OneOf) input objects keep their existing default
coercion behavior.

A runnable demonstration of a valid lookup and a rejected two-member request is
in [examples/oneof/main.go](examples/oneof/main.go) (`go run ./examples/oneof`
prints `ONEOF_EXAMPLE_OK`), and the coverage lives in `oneof_target_test.go`.

### Third Party Libraries
| Name          | Author        | Description  |
|:-------------:|:-------------:|:------------:|
| [graphql-go-handler](https://github.com/graphql-go/graphql-go-handler) | [Hafiz Ismail](https://github.com/sogko) | Middleware to handle GraphQL queries through HTTP requests. |
| [graphql-relay-go](https://github.com/graphql-go/graphql-relay-go) | [Hafiz Ismail](https://github.com/sogko) | Lib to construct a graphql-go server supporting react-relay. |
| [golang-relay-starter-kit](https://github.com/sogko/golang-relay-starter-kit) | [Hafiz Ismail](https://github.com/sogko) | Barebones starting point for a Relay application with Golang GraphQL server. |
| [dataloader](https://github.com/nicksrandall/dataloader) | [Nick Randall](https://github.com/nicksrandall) | [DataLoader](https://github.com/facebook/dataloader) implementation in Go. |

### Blog Posts
- [Golang + GraphQL + Relay](https://wehavefaces.net/learn-golang-graphql-relay-1-e59ea174a902)

