package main

import (
 "encoding/json"
 "fmt"
 "reflect"
 "github.com/graphql-go/graphql"
)

func must(ok bool, msg string) { if !ok {panic(msg)} }
func main() {
 var doc *graphql.Object
 node:=graphql.NewInterface(graphql.InterfaceConfig{Name:"Node",Fields:graphql.Fields{"id":&graphql.Field{Type:graphql.NewNonNull(graphql.ID)}},ResolveType:func(p graphql.ResolveTypeParams)*graphql.Object{return doc}})
 doc=graphql.NewObject(graphql.ObjectConfig{Name:"Document",Interfaces:[]*graphql.Interface{node},Fields:graphql.Fields{"id":&graphql.Field{Type:graphql.NewNonNull(graphql.ID)},"title":&graphql.Field{Type:graphql.String}}})
 root:=graphql.NewObject(graphql.ObjectConfig{Name:"Query",Fields:graphql.Fields{"node":&graphql.Field{Type:node,Resolve:func(p graphql.ResolveParams)(interface{},error){return map[string]interface{}{"id":"d1","title":"Draft"},nil}}}})
 schema,err:=graphql.NewSchema(graphql.SchemaConfig{Query:root,Types:[]graphql.Type{doc}});must(err==nil,fmt.Sprint(err))
 result:=graphql.Do(graphql.Params{Schema:schema,RequestString:`{ node { id ... on Document { title } } __type(name:"Document") { interfaces { name } } }`})
 must(len(result.Errors)==0,fmt.Sprint(result.Errors))
 want:=map[string]interface{}{"node":map[string]interface{}{"id":"d1","title":"Draft"},"__type":map[string]interface{}{"interfaces":[]interface{}{map[string]interface{}{"name":"Node"}}}}
 raw,_:=json.Marshal(result.Data);var actual map[string]interface{};json.Unmarshal(raw,&actual)
 must(reflect.DeepEqual(actual,want),string(raw))
 must(len(schema.PossibleTypes(node))==1 && schema.PossibleTypes(node)[0]==doc,"possibleTypes mismatch")
 must(schema.IsPossibleType(node,doc),"object membership mismatch")
 _,supported:=reflect.TypeOf(graphql.InterfaceConfig{}).FieldByName("Interfaces");
 fmt.Printf("BASELINE objects=1 possibleTypes=1 id=d1 title=Draft interfaces=Node inheritanceConfig=%t\n",supported)
 fmt.Println(string(raw))
}
