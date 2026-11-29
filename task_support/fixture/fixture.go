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
 func Direct(s Secret) { Sink(string(s)); return }
 func Snapshot(s Secret) { x:=string(s); defer Sink(x); x="public"; _=x; return }
 func CaptureClean(s Secret) { x:=string(s); defer func(){Sink(x)}(); x="public"; return }
 func OrderSafe(s Secret) { x:=string(s); defer func(){Sink(x)}(); defer func(){x="public"}(); return }
 func OrderBad(s Secret) { x:=string(s); defer func(){x="public"}(); defer func(){Sink(x)}(); return }
 func BranchSafe(s Secret,b bool) { x:=string(s); if b {defer func(){Sink(x)}(); defer func(){x="public"}()} else {defer Sink("public")}; return }
 func LoopSnapshots(s Secret,n int) { x:=string(s); for i:=0;i<n;i++ {defer Sink(x); x="public"}; return }
 func LoopCells(s Secret,n int) { x:=string(s); for i:=0;i<n;i++ {defer func(){Sink(x)}()}; x="public"; return }
 func PanicSnapshot(s Secret) { defer Sink(string(s)); panic(0) }
 func Suppressed(s Secret) {
   defer Sink(string(s)) // levee.DoNotReport
   return
 }
`
var APICases=[]struct{Name string; Count int}{
 {"Snapshot",1},{"CaptureClean",0},{"OrderSafe",0},{"OrderBad",1},{"BranchSafe",0},{"LoopSnapshots",1},{"LoopCells",0},{"PanicSnapshot",1},
}
