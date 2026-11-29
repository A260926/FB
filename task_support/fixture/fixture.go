package fixture

import (
 "go/ast"
 "go/parser"
 "go/token"
 "go/types"
 "runtime"
 "golang.org/x/tools/go/ssa"
)

type Unit struct { Fset *token.FileSet; Files []*ast.File; Info *types.Info; Types *types.Package; Pkg *ssa.Package }
func Build(text string) (*Unit,error) {
 fs:=token.NewFileSet()
 file,err:=parser.ParseFile(fs,"fixture.go",text,parser.ParseComments); if err!=nil{return nil,err}
 info:=&types.Info{Types:map[ast.Expr]types.TypeAndValue{},Defs:map[*ast.Ident]types.Object{},Uses:map[*ast.Ident]types.Object{},Implicits:map[ast.Node]types.Object{},Selections:map[*ast.SelectorExpr]*types.Selection{},Scopes:map[ast.Node]*types.Scope{}}
 cfg:=types.Config{Sizes:types.SizesFor("gc",runtime.GOARCH)}
 typ,err:=cfg.Check("fixture",fs,[]*ast.File{file},info); if err!=nil{return nil,err}
 prog:=ssa.NewProgram(fs,ssa.SanityCheckFunctions)
 pkg:=prog.CreatePackage(typ,[]*ast.File{file},info,true);pkg.Build()
 return &Unit{fs,[]*ast.File{file},info,typ,pkg},nil
}
const Program=`package fixture
type Secret string
func Sink(s string) {}
func Direct(s Secret) { Sink(string(s)) }
func Clean(s Secret) { Sink("public") }
func FIFO(s Secret) { c:=make(chan string,2); c<-"public"; c<-string(s); Sink(<-c); Sink(<-c) }
func Closed(s Secret) { c:=make(chan string,1); c<-string(s); close(c); Sink(<-c); Sink(<-c) }
func Handshake(s Secret) { c:=make(chan string); go func(c chan string,v string){c<-v}(c,string(s)); Sink(<-c) }
func Impossible(s Secret) { c:=make(chan string); c<-string(s); Sink(<-c) }
func SelectEmpty(s Secret) { c:=make(chan string,1); select {case c<-string(s):case v:=<-c: Sink(v)} }
`
