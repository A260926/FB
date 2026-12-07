package catalog

import (
	"context"
	"github.com/graphql-go/graphql"
)

type Service struct {
	Store     *Store
	OwnerType *graphql.Object
}

func New(s *Store) *Service {
	return &Service{Store: s, OwnerType: graphql.NewObject(graphql.ObjectConfig{Name: "Owner", Fields: graphql.Fields{
		"id":   &graphql.Field{Type: graphql.NewNonNull(graphql.ID), Resolve: func(p graphql.ResolveParams) (interface{}, error) { return p.Source.(Owner).ID, nil }},
		"name": &graphql.Field{Type: graphql.NewNonNull(graphql.String), Resolve: func(p graphql.ResolveParams) (interface{}, error) { return p.Source.(Owner).Name, nil }},
	}})}
}
func (s *Service) OwnerField() *graphql.Field {
	return &graphql.Field{Type: graphql.NewNonNull(s.OwnerType), Args: graphql.FieldConfigArgument{"tag": &graphql.ArgumentConfig{Type: graphql.String}}, Resolve: func(p graphql.ResolveParams) (interface{}, error) {
		id := p.Source.(Card).OwnerID
		owners, err := s.Store.OwnersByID([]string{id})
		if err != nil {
			return nil, err
		}
		return owners[id], nil
	}}
}

// Schema accepts an owner field strategy. nil uses the existing per-card path.
func (s *Service) Schema(owner *graphql.Field, thunk bool, nonNullItems bool) (graphql.Schema, error) {
	if owner == nil {
		owner = s.OwnerField()
	}
	card := graphql.NewObject(graphql.ObjectConfig{Name: "Card", Fields: graphql.Fields{
		"id": &graphql.Field{Type: graphql.NewNonNull(graphql.ID), Resolve: func(p graphql.ResolveParams) (interface{}, error) { return p.Source.(Card).ID, nil }}, "owner": owner,
	}})
	var cardsType graphql.Output = graphql.NewNonNull(graphql.NewList(card))
	if nonNullItems {
		cardsType = graphql.NewList(graphql.NewNonNull(card))
	}
	return graphql.NewSchema(graphql.SchemaConfig{Query: graphql.NewObject(graphql.ObjectConfig{Name: "Query", Fields: graphql.Fields{
		"health": &graphql.Field{Type: graphql.String, Resolve: func(graphql.ResolveParams) (interface{}, error) { return "ok", nil }},
		"cards": &graphql.Field{Type: cardsType, Resolve: func(p graphql.ResolveParams) (interface{}, error) {
			rows := append([]Card(nil), s.Store.Cards...)
			if thunk {
				return func() (interface{}, error) { return rows, nil }, nil
			}
			return rows, nil
		}},
	}})})
}

const Query = `query Catalog($more:Boolean!){health cards{id primary:owner(tag:"first"){name} ...Extra}} fragment Extra on Card {secondary:owner(tag:"second") @include(if:$more){name}}`

func (s *Service) Run(ctx context.Context, schema graphql.Schema, query string, vars map[string]interface{}) *graphql.Result {
	return graphql.Do(graphql.Params{Schema: schema, Context: ctx, RequestString: query, VariableValues: vars})
}
