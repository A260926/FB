package graphql_test

import (
	"encoding/json"
	"reflect"
	"strings"
	"testing"

	"github.com/graphql-go/graphql"
	"github.com/graphql-go/graphql/task_support/taskcheck"
)

// inheritanceFixture builds the core contract family used across the groups:
// Node <- Resource <- NamedResource, with Document implementing all of them.
// NodeTwin is an unrelated interface with the exact same field and the same
// possible type, Nodelike is an unrelated interface without any object.
type inheritanceFixture struct {
	schema        graphql.Schema
	node          *graphql.Interface
	resource      *graphql.Interface
	namedResource *graphql.Interface
	nodeTwin      *graphql.Interface
	nodelike      *graphql.Interface
	document      *graphql.Object
	asset         *graphql.Object
	searchResult  *graphql.Union
}

func newInheritanceFixture(t *testing.T) *inheritanceFixture {
	f := &inheritanceFixture{}

	f.node = graphql.NewInterface(graphql.InterfaceConfig{
		Name: "Node",
		Fields: graphql.Fields{
			"id": &graphql.Field{Type: graphql.NewNonNull(graphql.ID)},
		},
		ResolveType: func(p graphql.ResolveTypeParams) *graphql.Object { return f.document },
	})
	f.resource = graphql.NewInterface(graphql.InterfaceConfig{
		Name:       "Resource",
		Interfaces: []*graphql.Interface{f.node},
		Fields: graphql.Fields{
			"id":    &graphql.Field{Type: graphql.NewNonNull(graphql.ID)},
			"title": &graphql.Field{Type: graphql.String},
		},
		ResolveType: func(p graphql.ResolveTypeParams) *graphql.Object { return f.document },
	})
	f.namedResource = graphql.NewInterface(graphql.InterfaceConfig{
		Name:       "NamedResource",
		Interfaces: []*graphql.Interface{f.resource, f.node},
		Fields: graphql.Fields{
			"id":    &graphql.Field{Type: graphql.NewNonNull(graphql.ID)},
			"title": &graphql.Field{Type: graphql.String},
			"name":  &graphql.Field{Type: graphql.String},
		},
		ResolveType: func(p graphql.ResolveTypeParams) *graphql.Object { return f.document },
	})
	f.nodeTwin = graphql.NewInterface(graphql.InterfaceConfig{
		Name: "NodeTwin",
		Fields: graphql.Fields{
			"id": &graphql.Field{Type: graphql.NewNonNull(graphql.ID)},
		},
		ResolveType: func(p graphql.ResolveTypeParams) *graphql.Object { return f.document },
	})
	f.nodelike = graphql.NewInterface(graphql.InterfaceConfig{
		Name: "Nodelike",
		Fields: graphql.Fields{
			"id": &graphql.Field{Type: graphql.NewNonNull(graphql.ID)},
		},
	})

	f.document = graphql.NewObject(graphql.ObjectConfig{
		Name: "Document",
		Interfaces: []*graphql.Interface{
			f.namedResource, f.resource, f.node, f.nodeTwin,
		},
		Fields: graphql.Fields{
			"id":    &graphql.Field{Type: graphql.NewNonNull(graphql.ID)},
			"title": &graphql.Field{Type: graphql.String},
			"name":  &graphql.Field{Type: graphql.String},
		},
	})
	f.asset = graphql.NewObject(graphql.ObjectConfig{
		Name:       "Asset",
		Interfaces: []*graphql.Interface{f.node},
		Fields: graphql.Fields{
			"id": &graphql.Field{Type: graphql.NewNonNull(graphql.ID)},
		},
	})
	f.searchResult = graphql.NewUnion(graphql.UnionConfig{
		Name:  "SearchResult",
		Types: []*graphql.Object{f.document, f.asset},
		ResolveType: func(p graphql.ResolveTypeParams) *graphql.Object {
			return f.document
		},
	})

	root := graphql.NewObject(graphql.ObjectConfig{
		Name: "Query",
		Fields: graphql.Fields{
			"node": &graphql.Field{
				Type: f.node,
				Resolve: func(p graphql.ResolveParams) (interface{}, error) {
					return map[string]interface{}{"id": "d1", "title": "Draft", "name": "Spec"}, nil
				},
			},
			"resource": &graphql.Field{
				Type: f.resource,
				Resolve: func(p graphql.ResolveParams) (interface{}, error) {
					return map[string]interface{}{"id": "d1", "title": "Draft", "name": "Spec"}, nil
				},
			},
			"named": &graphql.Field{
				Type: f.namedResource,
				Resolve: func(p graphql.ResolveParams) (interface{}, error) {
					return map[string]interface{}{"id": "d1", "title": "Draft", "name": "Spec"}, nil
				},
			},
			"search": &graphql.Field{
				Type: f.searchResult,
				Resolve: func(p graphql.ResolveParams) (interface{}, error) {
					return map[string]interface{}{"id": "d1", "title": "Draft", "name": "Spec"}, nil
				},
			},
			"version": &graphql.Field{
				Type: graphql.String,
				Resolve: func(p graphql.ResolveParams) (interface{}, error) {
					return "v1", nil
				},
			},
		},
	})

	schema, err := graphql.NewSchema(graphql.SchemaConfig{
		Query: root,
		Types: []graphql.Type{f.nodelike},
	})
	if err != nil {
		t.Fatalf("failed to build inheritance schema: %v", err)
	}
	f.schema = schema
	return f
}

func doQuery(c *taskcheck.C, schema graphql.Schema, query string) (map[string]interface{}, []interface{}) {
	result := graphql.Do(graphql.Params{Schema: schema, RequestString: query})
	raw, err := json.Marshal(result.Data)
	c.Check(err == nil, "marshal result data: %v", err)
	var data map[string]interface{}
	if err == nil {
		c.Check(json.Unmarshal(raw, &data) == nil, "unmarshal result data")
	}
	errs := []interface{}{}
	for _, e := range result.Errors {
		errs = append(errs, e.Message)
	}
	return data, errs
}

func typeNames(values interface{}) []string {
	rows, ok := values.([]interface{})
	if !ok {
		return nil
	}
	names := []string{}
	for _, row := range rows {
		entry, ok := row.(map[string]interface{})
		if !ok {
			continue
		}
		if name, ok := entry["name"].(string); ok {
			names = append(names, name)
		}
	}
	return names
}

func containsName(names []string, expected string) bool {
	for _, name := range names {
		if name == expected {
			return true
		}
	}
	return false
}

func inheritanceIDField() graphql.Fields {
	return graphql.Fields{"id": &graphql.Field{Type: graphql.NewNonNull(graphql.ID)}}
}

// TestInterfaceInheritance_Graph covers schema construction, the explicit
// declaration graph, introspection and the schema type table.
func TestInterfaceInheritance_Graph(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		f := newInheritanceFixture(t)

		// The basic chain and the multi-parent declaration all build.
		c.Check(f.schema.Type("Node") != nil, "Node must be in the schema type table")
		c.Check(f.schema.Type("Resource") != nil, "Resource must be in the schema type table")
		c.Check(f.schema.Type("NamedResource") != nil, "NamedResource must be in the schema type table")
		c.Check(f.schema.Type("Document") != nil, "Document must be in the schema type table")

		// Interfaces() exposes exactly the declared parents, in order.
		c.Check(reflect.DeepEqual(f.resource.Interfaces(), []*graphql.Interface{f.node}),
			"Resource must declare Node as its only parent")
		resourceParentNames := typeNames(toIntrospectionRows(f.resource.Interfaces()))
		c.Check(reflect.DeepEqual(resourceParentNames, []string{"Node"}),
			"Resource parent names = %v, want [Node]", resourceParentNames)
		namedParents := f.namedResource.Interfaces()
		c.Check(len(namedParents) == 2, "NamedResource must declare Resource and Node")
		c.Check(namedParents[0] == f.resource && namedParents[1] == f.node,
			"NamedResource must keep declaration order [Resource, Node]")

		// Fields are never copied from parents: every type only exposes the
		// fields it declared itself.
		c.Check(len(f.node.Fields()) == 1, "Node declares only id, got %d fields", len(f.node.Fields()))
		c.Check(len(f.resource.Fields()) == 2, "Resource declares only id and title, got %d fields", len(f.resource.Fields()))
		c.Check(len(f.namedResource.Fields()) == 3, "NamedResource declares id, title and name, got %d fields", len(f.namedResource.Fields()))
		_, hasNameOnResource := f.resource.Fields()["name"]
		c.Check(!hasNameOnResource, "Resource must not inherit NamedResource's name field")

		// Introspection of the sub-interface, a middle interface and the root.
		introQuery := `{
			named: __type(name: "NamedResource") {
				kind
				name
				interfaces { name }
				possibleTypes { name }
			}
			resource: __type(name: "Resource") {
				interfaces { name }
				possibleTypes { name }
			}
			node: __type(name: "Node") {
				interfaces { name }
				possibleTypes { name }
			}
			document: __type(name: "Document") {
				kind
				interfaces { name }
				possibleTypes { name }
			}
		}`
		data, errs := doQuery(c, f.schema, introQuery)
		c.Check(len(errs) == 0, "introspection query returned errors: %v", errs)

		named, _ := data["named"].(map[string]interface{})
		c.Check(named["kind"] == "INTERFACE", "NamedResource kind = %v", named["kind"])
		namedInterfaceNames := typeNames(named["interfaces"])
		c.Check(reflect.DeepEqual(namedInterfaceNames, []string{"Resource", "Node"}),
			"NamedResource interfaces = %v", namedInterfaceNames)
		namedPossibleNames := typeNames(named["possibleTypes"])
		c.Check(reflect.DeepEqual(namedPossibleNames, []string{"Document"}),
			"NamedResource possibleTypes must list Document once and no interfaces, got %v", namedPossibleNames)

		resource, _ := data["resource"].(map[string]interface{})
		c.Check(reflect.DeepEqual(typeNames(resource["interfaces"]), []string{"Node"}),
			"Resource interfaces = %v", typeNames(resource["interfaces"]))
		c.Check(reflect.DeepEqual(typeNames(resource["possibleTypes"]), []string{"Document"}),
			"Resource possibleTypes = %v", typeNames(resource["possibleTypes"]))

		node, _ := data["node"].(map[string]interface{})
		c.Check(len(typeNames(node["interfaces"])) == 0, "Node must report an empty interfaces list")
		nodePossibleNames := typeNames(node["possibleTypes"])
		c.Check(containsName(nodePossibleNames, "Document") && containsName(nodePossibleNames, "Asset"),
			"Node possibleTypes must include both objects, got %v", nodePossibleNames)
		c.Check(len(nodePossibleNames) == 2, "Node possibleTypes must not duplicate objects, got %v", nodePossibleNames)

		document, _ := data["document"].(map[string]interface{})
		c.Check(document["kind"] == "OBJECT", "Document kind = %v", document["kind"])
		documentInterfaceNames := typeNames(document["interfaces"])
		c.Check(containsName(documentInterfaceNames, "NamedResource"), "Document must declare NamedResource")
		c.Check(containsName(documentInterfaceNames, "Resource"), "Document must declare Resource")
		c.Check(containsName(documentInterfaceNames, "Node"), "Document must declare Node")
		c.Check(document["possibleTypes"] == nil, "objects must not expose possibleTypes")

		// Membership helpers agree with introspection.
		c.Check(f.schema.IsPossibleType(f.namedResource, f.document), "Document is a possible NamedResource")
		c.Check(f.schema.IsPossibleType(f.node, f.document), "Document is a possible Node through inheritance")
		c.Check(f.schema.IsPossibleType(f.node, f.asset), "Asset is a possible Node")
		c.Check(len(f.schema.PossibleTypes(f.namedResource)) == 1, "NamedResource has one possible object")
		c.Check(len(f.schema.PossibleTypes(f.resource)) == 1, "Resource has one possible object")

		// Diamond inheritance with a shared ancestor builds, and the shared
		// ancestor is listed once.
		buildDiamondSchema(c)

		// A parent interface reachable only through an inheritance edge still
		// enters the schema type table.
		buildHiddenParentSchema(c)
	})
}

func toIntrospectionRows(interfaces []*graphql.Interface) []interface{} {
	rows := []interface{}{}
	for _, iface := range interfaces {
		rows = append(rows, map[string]interface{}{"name": iface.Name()})
	}
	return rows
}

func buildDiamondSchema(c *taskcheck.C) {
	var doc *graphql.Object
	node := graphql.NewInterface(graphql.InterfaceConfig{
		Name:   "DiamondNode",
		Fields: graphql.Fields{"id": &graphql.Field{Type: graphql.NewNonNull(graphql.ID)}},
		ResolveType: func(p graphql.ResolveTypeParams) *graphql.Object {
			return doc
		},
	})
	resource := graphql.NewInterface(graphql.InterfaceConfig{
		Name:       "DiamondResource",
		Interfaces: []*graphql.Interface{node},
		Fields: graphql.Fields{
			"id":    &graphql.Field{Type: graphql.NewNonNull(graphql.ID)},
			"title": &graphql.Field{Type: graphql.String},
		},
		ResolveType: func(p graphql.ResolveTypeParams) *graphql.Object { return doc },
	})
	versioned := graphql.NewInterface(graphql.InterfaceConfig{
		Name:       "DiamondVersioned",
		Interfaces: []*graphql.Interface{node},
		Fields: graphql.Fields{
			"id":      &graphql.Field{Type: graphql.NewNonNull(graphql.ID)},
			"version": &graphql.Field{Type: graphql.Int},
		},
		ResolveType: func(p graphql.ResolveTypeParams) *graphql.Object { return doc },
	})
	named := graphql.NewInterface(graphql.InterfaceConfig{
		Name:       "DiamondNamed",
		Interfaces: []*graphql.Interface{resource, versioned, node},
		Fields: graphql.Fields{
			"id":      &graphql.Field{Type: graphql.NewNonNull(graphql.ID)},
			"title":   &graphql.Field{Type: graphql.String},
			"version": &graphql.Field{Type: graphql.Int},
			"name":    &graphql.Field{Type: graphql.String},
		},
		ResolveType: func(p graphql.ResolveTypeParams) *graphql.Object { return doc },
	})
	doc = graphql.NewObject(graphql.ObjectConfig{
		Name:       "DiamondDocument",
		Interfaces: []*graphql.Interface{named, resource, versioned, node},
		Fields: graphql.Fields{
			"id":      &graphql.Field{Type: graphql.NewNonNull(graphql.ID)},
			"title":   &graphql.Field{Type: graphql.String},
			"version": &graphql.Field{Type: graphql.Int},
			"name":    &graphql.Field{Type: graphql.String},
		},
	})
	root := graphql.NewObject(graphql.ObjectConfig{
		Name:   "DiamondQuery",
		Fields: graphql.Fields{"named": &graphql.Field{Type: named}},
	})
	schema, err := graphql.NewSchema(graphql.SchemaConfig{Query: root, Types: []graphql.Type{doc}})
	c.Check(err == nil, "diamond schema must build, got %v", err)
	if err != nil {
		return
	}

	parents := named.Interfaces()
	c.Check(len(parents) == 3, "diamond child lists three parents, got %d", len(parents))
	parentNames := typeNames(toIntrospectionRows(parents))
	c.Check(containsName(parentNames, "DiamondNode"), "diamond child lists shared Node ancestor")
	seen := map[string]int{}
	for _, name := range parentNames {
		seen[name]++
	}
	c.Check(seen["DiamondNode"] == 1, "shared ancestor must not be duplicated, got %v", seen)
	c.Check(len(schema.PossibleTypes(node)) == 1, "shared ancestor resolves the same object once")
	c.Check(schema.PossibleTypes(node)[0] == doc, "shared ancestor possible type is the document object")
}

func buildHiddenParentSchema(c *taskcheck.C) {
	hidden := graphql.NewInterface(graphql.InterfaceConfig{
		Name:   "HiddenParent",
		Fields: graphql.Fields{"id": &graphql.Field{Type: graphql.NewNonNull(graphql.ID)}},
	})
	marker := graphql.NewInterface(graphql.InterfaceConfig{
		Name:       "VisibleMarker",
		Interfaces: []*graphql.Interface{hidden},
		Fields:     graphql.Fields{"id": &graphql.Field{Type: graphql.NewNonNull(graphql.ID)}},
	})
	root := graphql.NewObject(graphql.ObjectConfig{
		Name:   "HiddenQuery",
		Fields: graphql.Fields{"marker": &graphql.Field{Type: marker}},
	})
	schema, err := graphql.NewSchema(graphql.SchemaConfig{Query: root})
	c.Check(err == nil, "hidden-parent schema must build, got %v", err)
	if err != nil {
		return
	}
	c.Check(schema.Type("HiddenParent") != nil,
		"parent only reachable via an inheritance edge must still enter the type table")
	c.Check(schema.Type("VisibleMarker") != nil, "child interface must be in the type table")
}

// TestInterfaceInheritance_Contracts covers the NewSchema-time validation
// rules and the field-contract covariance checks.
func TestInterfaceInheritance_Contracts(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		queryRoot := func() *graphql.Object {
			return graphql.NewObject(graphql.ObjectConfig{
				Name:   "ContractsQuery",
				Fields: graphql.Fields{"id": &graphql.Field{Type: graphql.ID}},
			})
		}
		expectSchemaError := func(label string, types []graphql.Type, extra ...graphql.Type) {
			allTypes := append([]graphql.Type{}, types...)
			allTypes = append(allTypes, extra...)
			_, err := graphql.NewSchema(graphql.SchemaConfig{Query: queryRoot(), Types: allTypes})
			c.Check(err != nil, "%s: expected NewSchema error", label)
			if err != nil {
				c.Check(len(err.Error()) > 0, "%s: error must carry a message", label)
			}
		}

		idField := graphql.Fields{"id": &graphql.Field{Type: graphql.NewNonNull(graphql.ID)}}
		grand := graphql.NewInterface(graphql.InterfaceConfig{Name: "Grand", Fields: idField})
		parent := graphql.NewInterface(graphql.InterfaceConfig{
			Name: "Parent", Interfaces: []*graphql.Interface{grand}, Fields: idField,
		})

		// Duplicate entry in a declaration list.
		dupChild := graphql.NewInterface(graphql.InterfaceConfig{
			Name: "DupChild", Interfaces: []*graphql.Interface{parent, parent}, Fields: idField,
		})
		expectSchemaError("duplicate parent", []graphql.Type{grand, parent, dupChild})

		// Duplicate entry in an object interface declaration list.
		dupObject := graphql.NewObject(graphql.ObjectConfig{
			Name:       "DupObject",
			Interfaces: []*graphql.Interface{grand, grand},
			Fields:     idField,
		})
		expectSchemaError("duplicate object interface", []graphql.Type{grand, dupObject})

		// nil entry.
		nilChild := graphql.NewInterface(graphql.InterfaceConfig{
			Name: "NilChild", Interfaces: []*graphql.Interface{nil}, Fields: idField,
		})
		expectSchemaError("nil parent", []graphql.Type{nilChild})

		// Invalid configuration type.
		badTypeChild := graphql.NewInterface(graphql.InterfaceConfig{
			Name: "BadTypeChild", Interfaces: "not-a-list", Fields: idField,
		})
		expectSchemaError("invalid interfaces config type", []graphql.Type{badTypeChild})

		// Direct self inheritance via thunk.
		var self *graphql.Interface
		self = graphql.NewInterface(graphql.InterfaceConfig{
			Name: "Self",
			Interfaces: graphql.InterfacesThunk(func() []*graphql.Interface {
				return []*graphql.Interface{self}
			}),
			Fields: idField,
		})
		expectSchemaError("self inheritance", []graphql.Type{self})

		// Indirect cycle through thunks that mutually reference each other;
		// resolution must terminate instead of recursing forever.
		var cycleA, cycleB *graphql.Interface
		cycleA = graphql.NewInterface(graphql.InterfaceConfig{
			Name: "CycleA",
			Interfaces: graphql.InterfacesThunk(func() []*graphql.Interface {
				return []*graphql.Interface{cycleB}
			}),
			Fields: idField,
		})
		cycleB = graphql.NewInterface(graphql.InterfaceConfig{
			Name: "CycleB",
			Interfaces: graphql.InterfacesThunk(func() []*graphql.Interface {
				return []*graphql.Interface{cycleA}
			}),
			Fields: idField,
		})
		expectSchemaError("indirect inheritance cycle", []graphql.Type{cycleA, cycleB})

		// Interface implementing a sub-interface without listing ancestors.
		missingAncestor := graphql.NewInterface(graphql.InterfaceConfig{
			Name: "MissingAncestor", Interfaces: []*graphql.Interface{parent}, Fields: idField,
		})
		expectSchemaError("interface missing ancestor", []graphql.Type{grand, parent, missingAncestor})

		// Object implementing a sub-interface without listing ancestors.
		missingAncestorObject := graphql.NewObject(graphql.ObjectConfig{
			Name:       "MissingAncestorObject",
			Interfaces: []*graphql.Interface{parent},
			Fields:     idField,
		})
		expectSchemaError("object missing ancestor", []graphql.Type{grand, parent, missingAncestorObject})

		// Inherited field contracts: a missing parent field is an error and
		// proves parent fields are not silently copied.
		titledParent := graphql.NewInterface(graphql.InterfaceConfig{
			Name: "TitledParent",
			Fields: graphql.Fields{
				"id":    &graphql.Field{Type: graphql.NewNonNull(graphql.ID)},
				"title": &graphql.Field{Type: graphql.String},
			},
		})
		missingFieldChild := graphql.NewInterface(graphql.InterfaceConfig{
			Name:       "MissingFieldChild",
			Interfaces: []*graphql.Interface{titledParent},
			Fields:     idField,
		})
		expectSchemaError("missing inherited field", []graphql.Type{titledParent, missingFieldChild})

		// Object-side interface implementation rules remain enforced.
		badObject := graphql.NewObject(graphql.ObjectConfig{
			Name:       "BadObject",
			Interfaces: []*graphql.Interface{grand},
			Fields:     graphql.Fields{"other": &graphql.Field{Type: graphql.String}},
		})
		expectSchemaError("object missing interface field", []graphql.Type{grand, badObject})

		// Valid thunk-based declaration terminates and builds.
		thunkNode := graphql.NewInterface(graphql.InterfaceConfig{Name: "ThunkNode", Fields: idField})
		thunkCalls := 0
		thunkResource := graphql.NewInterface(graphql.InterfaceConfig{
			Name: "ThunkResource",
			Interfaces: graphql.InterfacesThunk(func() []*graphql.Interface {
				thunkCalls++
				return []*graphql.Interface{thunkNode}
			}),
			Fields: idField,
		})
		_, err := graphql.NewSchema(graphql.SchemaConfig{
			Query: queryRoot(),
			Types: []graphql.Type{thunkNode, thunkResource},
		})
		c.Check(err == nil, "thunk-based inheritance must build, got %v", err)
		c.Check(thunkCalls >= 1, "interfaces thunk must be evaluated")
		c.Check(reflect.DeepEqual(thunkResource.Interfaces(), []*graphql.Interface{thunkNode}),
			"thunk must resolve to the declared parent")

		// Covariance: narrowing Node to Resource is legal, including through
		// List and NonNull wrappers.
		buildCovarianceSchemas(c, queryRoot)
	})
}

func buildCovarianceSchemas(c *taskcheck.C, queryRoot func() *graphql.Object) {
	var doc *graphql.Object
	node := graphql.NewInterface(graphql.InterfaceConfig{
		Name:        "CovNode",
		Fields:      graphql.Fields{"id": &graphql.Field{Type: graphql.NewNonNull(graphql.ID)}},
		ResolveType: func(p graphql.ResolveTypeParams) *graphql.Object { return doc },
	})
	resource := graphql.NewInterface(graphql.InterfaceConfig{
		Name:       "CovResource",
		Interfaces: []*graphql.Interface{node},
		Fields: graphql.Fields{
			"id":    &graphql.Field{Type: graphql.NewNonNull(graphql.ID)},
			"title": &graphql.Field{Type: graphql.String},
		},
		ResolveType: func(p graphql.ResolveTypeParams) *graphql.Object { return doc },
	})
	doc = graphql.NewObject(graphql.ObjectConfig{
		Name:       "CovDocument",
		Interfaces: []*graphql.Interface{resource, node},
		Fields: graphql.Fields{
			"id":    &graphql.Field{Type: graphql.NewNonNull(graphql.ID)},
			"title": &graphql.Field{Type: graphql.String},
		},
	})

	holder := graphql.NewInterface(graphql.InterfaceConfig{
		Name: "CovHolder",
		Fields: graphql.Fields{
			"node":  &graphql.Field{Type: node},
			"items": &graphql.Field{Type: graphql.NewNonNull(graphql.NewList(node))},
		},
	})
	richHolder := graphql.NewInterface(graphql.InterfaceConfig{
		Name:       "CovRichHolder",
		Interfaces: []*graphql.Interface{holder},
		Fields: graphql.Fields{
			"node":  &graphql.Field{Type: resource},
			"items": &graphql.Field{Type: graphql.NewNonNull(graphql.NewList(resource))},
		},
	})
	_, err := graphql.NewSchema(graphql.SchemaConfig{
		Query: queryRoot(),
		Types: []graphql.Type{node, resource, doc, holder, richHolder},
	})
	c.Check(err == nil, "covariant return types (incl. List/NonNull) must build, got %v", err)

	// Incompatible output types still fail.
	scalarParent := graphql.NewInterface(graphql.InterfaceConfig{
		Name:   "ScalarParent",
		Fields: graphql.Fields{"f": &graphql.Field{Type: graphql.String}},
	})
	scalarBadChild := graphql.NewInterface(graphql.InterfaceConfig{
		Name:       "ScalarBadChild",
		Interfaces: []*graphql.Interface{scalarParent},
		Fields:     graphql.Fields{"f": &graphql.Field{Type: graphql.Int}},
	})
	_, err = graphql.NewSchema(graphql.SchemaConfig{
		Query: queryRoot(),
		Types: []graphql.Type{scalarParent, scalarBadChild},
	})
	c.Check(err != nil && strings.Contains(err.Error(), "expects type"),
		"incompatible covariant type must fail, got %v", err)

	// Argument types must stay identical.
	argParent := graphql.NewInterface(graphql.InterfaceConfig{
		Name: "ArgParent",
		Fields: graphql.Fields{
			"q": &graphql.Field{
				Type: graphql.String,
				Args: graphql.FieldConfigArgument{
					"id": &graphql.ArgumentConfig{Type: graphql.ID},
				},
			},
		},
	})
	argBadChild := graphql.NewInterface(graphql.InterfaceConfig{
		Name:       "ArgBadChild",
		Interfaces: []*graphql.Interface{argParent},
		Fields: graphql.Fields{
			"q": &graphql.Field{
				Type: graphql.String,
				Args: graphql.FieldConfigArgument{
					"id": &graphql.ArgumentConfig{Type: graphql.String},
				},
			},
		},
	})
	_, err = graphql.NewSchema(graphql.SchemaConfig{
		Query: queryRoot(),
		Types: []graphql.Type{argParent, argBadChild},
	})
	c.Check(err != nil && strings.Contains(err.Error(), "expects type"),
		"changed argument type must fail, got %v", err)

	// A sub-interface may not add a required argument the parent lacks.
	requiredArgChild := graphql.NewInterface(graphql.InterfaceConfig{
		Name:       "RequiredArgChild",
		Interfaces: []*graphql.Interface{argParent},
		Fields: graphql.Fields{
			"q": &graphql.Field{
				Type: graphql.String,
				Args: graphql.FieldConfigArgument{
					"id":   &graphql.ArgumentConfig{Type: graphql.ID},
					"must": &graphql.ArgumentConfig{Type: graphql.NewNonNull(graphql.String)},
				},
			},
		},
	})
	_, err = graphql.NewSchema(graphql.SchemaConfig{
		Query: queryRoot(),
		Types: []graphql.Type{argParent, requiredArgChild},
	})
	c.Check(err != nil && strings.Contains(err.Error(), "required type"),
		"extra required argument must fail, got %v", err)

	// An extra optional argument is allowed.
	optionalArgChild := graphql.NewInterface(graphql.InterfaceConfig{
		Name:       "OptionalArgChild",
		Interfaces: []*graphql.Interface{argParent},
		Fields: graphql.Fields{
			"q": &graphql.Field{
				Type: graphql.String,
				Args: graphql.FieldConfigArgument{
					"id":    &graphql.ArgumentConfig{Type: graphql.ID},
					"maybe": &graphql.ArgumentConfig{Type: graphql.String},
				},
			},
		},
	})
	_, err = graphql.NewSchema(graphql.SchemaConfig{
		Query: queryRoot(),
		Types: []graphql.Type{argParent, optionalArgChild},
	})
	c.Check(err == nil, "extra optional argument must build, got %v", err)

	// Unrelated interfaces are never subtypes: identical fields and even the
	// same possible type do not create a subtyping relationship.
	unrelatedIDField := inheritanceIDField()
	i1 := graphql.NewInterface(graphql.InterfaceConfig{Name: "UnrelatedOne", Fields: unrelatedIDField})
	i2 := graphql.NewInterface(graphql.InterfaceConfig{Name: "UnrelatedTwo", Fields: unrelatedIDField})
	sharedObject := graphql.NewObject(graphql.ObjectConfig{
		Name:       "SharedObject",
		Interfaces: []*graphql.Interface{i1, i2},
		Fields:     unrelatedIDField,
	})
	holderOne := graphql.NewInterface(graphql.InterfaceConfig{
		Name:   "HolderOne",
		Fields: graphql.Fields{"x": &graphql.Field{Type: i1}},
	})
	holderTwo := graphql.NewInterface(graphql.InterfaceConfig{
		Name:       "HolderTwo",
		Interfaces: []*graphql.Interface{holderOne},
		Fields:     graphql.Fields{"x": &graphql.Field{Type: i2}},
	})
	_, err = graphql.NewSchema(graphql.SchemaConfig{
		Query: queryRoot(),
		Types: []graphql.Type{i1, i2, sharedObject, holderOne, holderTwo},
	})
	c.Check(err != nil, "unrelated interfaces with shared possible types must not be subtypes, got nil error")
}

// TestInterfaceInheritance_Execution runs real queries through graphql.Do and
// checks that validation and execution agree for fragments on parent
// interfaces, sub-interfaces and objects, while unrelated same-field
// interfaces stay excluded.
func TestInterfaceInheritance_Execution(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		f := newInheritanceFixture(t)

		// Query through the root parent interface with named and inline
		// fragments on the parent, the sub-interface and the concrete object.
		fragmentQuery := `
			query AllFragments {
				node {
					__typename
					id
					...ResourceFields
					...NamedFields
					...DocumentFields
					... on Resource { title }
					... on NamedResource { name }
					... on Document { id title name }
				}
			}
			fragment ResourceFields on Resource { id title }
			fragment NamedFields on NamedResource { id name }
			fragment DocumentFields on Document { id title name }
		`
		data, errs := doQuery(c, f.schema, fragmentQuery)
		c.Check(len(errs) == 0, "inheritance fragments must validate and execute, got %v", errs)
		expectedNode := map[string]interface{}{
			"__typename": "Document",
			"id":         "d1",
			"title":      "Draft",
			"name":       "Spec",
		}
		c.Check(reflect.DeepEqual(data["node"], expectedNode),
			"fragment query data = %v, want %v", data["node"], expectedNode)

		// Each applicable level works on its own through the parent interface.
		parentOnly := `{ node { __typename id ... on Resource { title } } }`
		data, errs = doQuery(c, f.schema, parentOnly)
		c.Check(len(errs) == 0, "parent inline fragment must pass, got %v", errs)
		c.Check(reflect.DeepEqual(data["node"], map[string]interface{}{
			"__typename": "Document", "id": "d1", "title": "Draft",
		}), "parent fragment data = %v", data["node"])

		childOnly := `{ node { id ... on NamedResource { name } } }`
		data, errs = doQuery(c, f.schema, childOnly)
		c.Check(len(errs) == 0, "sub-interface inline fragment must pass, got %v", errs)
		c.Check(reflect.DeepEqual(data["node"], map[string]interface{}{
			"id": "d1", "name": "Spec",
		}), "sub-interface fragment data = %v", data["node"])

		// Named fragments behave identically to inline fragments.
		namedFragmentQuery := `
			{ node { ...NodeDoc } }
			fragment NodeDoc on Node { id ... on Document { title name } }
		`
		data, errs = doQuery(c, f.schema, namedFragmentQuery)
		c.Check(len(errs) == 0, "named fragment chain must pass, got %v", errs)
		c.Check(reflect.DeepEqual(data["node"], map[string]interface{}{
			"id": "d1", "title": "Draft", "name": "Spec",
		}), "named fragment data = %v", data["node"])

		// An unrelated interface with the same fields and the same possible
		// type cannot be spread into a Node selection.
		twinInline := `{ node { ... on NodeTwin { id } } }`
		_, errs = doQuery(c, f.schema, twinInline)
		c.Check(len(errs) == 1, "NodeTwin inline fragment must be rejected, got %v", errs)
		if len(errs) == 1 {
			c.Check(strings.Contains(errs[0].(string), "can never be of type"),
				"rejection message = %v", errs[0])
		}

		twinNamed := `
			{ node { ...TwinFragment } }
			fragment TwinFragment on NodeTwin { id }
		`
		_, errs = doQuery(c, f.schema, twinNamed)
		c.Check(len(errs) >= 1, "NodeTwin named fragment must be rejected, got %v", errs)

		// An unrelated interface without any possible type is rejected too.
		nodelikeInline := `{ node { ... on Nodelike { id } } }`
		_, errs = doQuery(c, f.schema, nodelikeInline)
		c.Check(len(errs) >= 1, "Nodelike inline fragment must be rejected, got %v", errs)

		// The same unrelated fragment is valid where its own type is in scope,
		// proving the rejection is about inheritance, not field shape.
		twinScope := `{ __type(name: "NodeTwin") { name kind } }`
		data, errs = doQuery(c, f.schema, twinScope)
		c.Check(len(errs) == 0, "NodeTwin introspection must work, got %v", errs)
		twinType, _ := data["__type"].(map[string]interface{})
		c.Check(twinType["name"] == "NodeTwin" && twinType["kind"] == "INTERFACE",
			"NodeTwin introspection data = %v", twinType)

		// Querying through the sub-interface and the middle interface returns
		// the same concrete Document.
		namedQuery := `{ named { __typename id title name } }`
		data, errs = doQuery(c, f.schema, namedQuery)
		c.Check(len(errs) == 0, "sub-interface query must execute, got %v", errs)
		c.Check(reflect.DeepEqual(data["named"], expectedNode),
			"named query data = %v", data["named"])

		resourceQuery := `{ resource { __typename id title } }`
		data, errs = doQuery(c, f.schema, resourceQuery)
		c.Check(len(errs) == 0, "middle interface query must execute, got %v", errs)
		c.Check(reflect.DeepEqual(data["resource"], map[string]interface{}{
			"__typename": "Document", "id": "d1", "title": "Draft",
		}), "resource query data = %v", data["resource"])

		// Union behavior is preserved alongside inheritance.
		unionQuery := `{ search { __typename ... on Document { id title name } ... on Asset { id } } }`
		data, errs = doQuery(c, f.schema, unionQuery)
		c.Check(len(errs) == 0, "union query must execute, got %v", errs)
		c.Check(reflect.DeepEqual(data["search"], map[string]interface{}{
			"__typename": "Document", "id": "d1", "title": "Draft", "name": "Spec",
		}), "union data = %v", data["search"])

		// Plain scalar queries are unaffected.
		plainQuery := `{ version }`
		data, errs = doQuery(c, f.schema, plainQuery)
		c.Check(len(errs) == 0, "plain query must execute, got %v", errs)
		c.Check(reflect.DeepEqual(data, map[string]interface{}{"version": "v1"}),
			"plain query data = %v", data)

		// Introspection through Do shows declared parents and real objects.
		introQuery := `{
			__type(name: "NamedResource") {
				interfaces { name }
				possibleTypes { name }
			}
		}`
		data, errs = doQuery(c, f.schema, introQuery)
		c.Check(len(errs) == 0, "introspection must execute, got %v", errs)
		namedType, _ := data["__type"].(map[string]interface{})
		c.Check(reflect.DeepEqual(typeNames(namedType["interfaces"]), []string{"Resource", "Node"}),
			"introspected interfaces = %v", typeNames(namedType["interfaces"]))
		c.Check(reflect.DeepEqual(typeNames(namedType["possibleTypes"]), []string{"Document"}),
			"introspected possibleTypes must contain the object once, got %v",
			typeNames(namedType["possibleTypes"]))

		// The concrete object is reachable from every ancestor interface.
		// Node is also implemented by Asset, so it lists both objects once.
		nodePossible := f.schema.PossibleTypes(f.node)
		c.Check(len(nodePossible) == 2, "Node possible types = %v, want [Document Asset]", nodePossible)
		nodeNames := []string{}
		for _, object := range nodePossible {
			nodeNames = append(nodeNames, object.Name())
		}
		c.Check(containsName(nodeNames, "Document") && containsName(nodeNames, "Asset"),
			"Node possible type names = %v", nodeNames)
		for _, iface := range []*graphql.Interface{f.resource, f.namedResource} {
			possible := f.schema.PossibleTypes(iface)
			c.Check(len(possible) == 1 && possible[0] == f.document,
				"%s possible types = %v, want [Document]", iface.Name(), possible)
			c.Check(f.schema.IsPossibleType(iface, f.document),
				"Document must be a possible type of %s", iface.Name())
		}
		c.Check(f.schema.IsPossibleType(f.node, f.document) && f.schema.IsPossibleType(f.node, f.asset),
			"both Document and Asset are possible Node types")
	})
}
