// Command oneof demonstrates GraphQL September 2025 OneOf Input Objects with
// the programmatic schema API: a lookup argument that accepts exactly one of
// an email address or an id. It runs one valid lookup and one rejected
// two-member request, then prints ONEOF_EXAMPLE_OK.
package main

import (
	"fmt"
	"log"

	"github.com/graphql-go/graphql"
)

// choiceType is a OneOf input object: callers must supply exactly one of
// email or id, and the supplied value must be non-null. Every member is
// nullable and none declares a default value, as required for OneOf types.
var choiceType = graphql.NewInputObject(graphql.InputObjectConfig{
	Name:        "Choice",
	Description: "A lookup key: exactly one of email or id must be provided.",
	IsOneOf:     true,
	Fields: graphql.InputObjectConfigFieldMap{
		"email": &graphql.InputObjectFieldConfig{
			Type:        graphql.String,
			Description: "Look up the user by email address.",
		},
		"id": &graphql.InputObjectFieldConfig{
			Type:        graphql.ID,
			Description: "Look up the user by their numeric id.",
		},
	},
})

func main() {
	queryType := graphql.NewObject(graphql.ObjectConfig{
		Name: "Query",
		Fields: graphql.Fields{
			"find": &graphql.Field{
				Type: graphql.String,
				Args: graphql.FieldConfigArgument{
					"by": &graphql.ArgumentConfig{
						Type:        choiceType,
						Description: "The OneOf lookup selector.",
					},
				},
				Resolve: func(p graphql.ResolveParams) (interface{}, error) {
					// By the time the resolver runs, the OneOf rules have
					// already guaranteed that exactly one non-null member
					// is present and that it matches its scalar type.
					by, _ := p.Args["by"].(map[string]interface{})
					if email, ok := by["email"].(string); ok {
						return "user(email=" + email + ")", nil
					}
					if id, ok := by["id"].(string); ok {
						return "user(id=" + id + ")", nil
					}
					return nil, fmt.Errorf("find: no OneOf member selected")
				},
			},
		},
	})

	schema, err := graphql.NewSchema(graphql.SchemaConfig{Query: queryType})
	if err != nil {
		log.Fatalf("failed to build OneOf schema: %v", err)
	}

	// 1. Valid request: exactly one member (email).
	valid := graphql.Do(graphql.Params{
		Schema: schema,
		RequestString: `
			query FindByEmail {
				find(by: { email: "ada@example.com" })
			}
		`,
	})
	if len(valid.Errors) != 0 {
		log.Fatalf("valid OneOf request was rejected: %+v", valid.Errors)
	}
	validData, _ := valid.Data.(map[string]interface{})
	fmt.Printf("valid lookup result: %v\n", validData["find"])

	// The same OneOf accepts the other member (id) as well.
	byID := graphql.Do(graphql.Params{
		Schema:        schema,
		RequestString: `{ find(by: { id: "42" }) }`,
	})
	if len(byID.Errors) != 0 {
		log.Fatalf("valid OneOf id request was rejected: %+v", byID.Errors)
	}
	byIDData, _ := byID.Data.(map[string]interface{})
	fmt.Printf("valid lookup result: %v\n", byIDData["find"])

	// 2. Invalid request: two members provided. The request is rejected
	// during validation/coercion and the resolver is never invoked.
	both := graphql.Do(graphql.Params{
		Schema: schema,
		RequestString: `
			query FindByBoth {
				find(by: { email: "ada@example.com", id: "42" })
			}
		`,
	})
	if len(both.Errors) == 0 {
		log.Fatal("expected the two-member OneOf request to be rejected")
	}
	fmt.Printf("rejected two-member request with %d error(s): %s\n",
		len(both.Errors), both.Errors[0].Message)

	// 3. Invalid request: empty OneOf object.
	empty := graphql.Do(graphql.Params{
		Schema:        schema,
		RequestString: `{ find(by: {}) }`,
	})
	if len(empty.Errors) == 0 {
		log.Fatal("expected the empty OneOf request to be rejected")
	}
	fmt.Printf("rejected empty OneOf request with %d error(s)\n", len(empty.Errors))

	fmt.Println("ONEOF_EXAMPLE_OK")
}
