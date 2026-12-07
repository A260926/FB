package main

import (
	"errors"
	"fmt"
	p "github.com/alecthomas/participle/v2"
	"github.com/alecthomas/participle/v2/lexer"
	"strings"
)

var calls int

type Counted string

func (c *Counted) Capture(v []string) error { calls++; *c = Counted(strings.Join(v, "")); return nil }

type Item struct {
	Key   Counted `parser:"@Ident"`
	Value *Value  `parser:"\"=\" @@ \";\""`
}
type Value struct {
	Number   *int    `parser:"@Int"`
	Children []*Item `parser:"| \"(\" @@* \")\""`
}
type Block struct {
	Name  Counted `parser:"\"box\" @Ident"`
	Items []*Item `parser:"\"{\" @@* \"}\""`
}
type Doc struct {
	Blocks []*Block `parser:"@@*"`
}
type Unsupported struct{}

func (*Unsupported) Parse(*lexer.PeekingLexer) error { panic("custom parser must not execute") }

type NoFiniteExit struct {
	Next *NoFiniteExit `parser:"\"a\" @@"`
}

func main() {
	parser := p.MustBuild[Doc]()
	a, e := parser.CompleteString("input.dsl", "box demo {")
	if e != nil || a.CanEnd || strings.Join(a.Literals, ",") != "}" || strings.Join(a.TokenTypes, ",") != "Ident" || calls != 0 {
		panic(fmt.Sprintf("frontier %+v %v calls=%d", a, e, calls))
	}
	a, e = parser.CompleteString("input.dsl", "box demo { width =")
	if e != nil || a.CanEnd || strings.Join(a.Literals, ",") != "(" || strings.Join(a.TokenTypes, ",") != "Int" || calls != 0 {
		panic("nested frontier or captures")
	}
	a, e = parser.CompleteString("input.dsl", "box demo { node = ( leaf = 3; )")
	if e != nil || a.CanEnd || strings.Join(a.Literals, ",") != ";" || len(a.TokenTypes) != 0 || calls != 0 {
		panic("recursive return frontier")
	}
	vp, e := p.ParserForProduction[Value](parser)
	if e != nil {
		panic(e)
	}
	a, e = vp.CompleteString("value.dsl", "(")
	if e != nil || a.CanEnd || strings.Join(a.Literals, ",") != ")" || strings.Join(a.TokenTypes, ",") != "Ident" {
		panic("production root frontier")
	}
	tokens, e := parser.Lex("input.dsl", strings.NewReader("box demo {}"))
	if e != nil {
		panic(e)
	}
	a, e = parser.CompleteTokens(tokens)
	if e != nil || !a.CanEnd || strings.Join(a.Literals, ",") != "box" || calls != 0 {
		panic("tokens closure")
	}
	a.Literals[0] = "bad"
	a, e = parser.CompleteString("input.dsl", "")
	if e != nil || !a.CanEnd || strings.Join(a.Literals, ",") != "box" {
		panic("result alias")
	}
	doc, e := parser.ParseString("input.dsl", "box demo { width = 2; }")
	if e != nil || len(doc.Blocks) != 1 || calls != 2 {
		panic("strict parser changed")
	}
	unsupported := p.MustBuild[Unsupported]()
	_, e = unsupported.CompleteString("custom", "")
	if !errors.Is(e, p.ErrCompletionUnsupported) {
		panic("unsupported custom parser")
	}
	dead := p.MustBuild[NoFiniteExit]()
	for _, prefix := range []string{"", "a"} {
		result, err := dead.CompleteString("no-finite-exit.dsl", prefix)
		if result != nil || !errors.Is(err, p.ErrCompletionPrefix) {
			panic("nonproductive recursion has no finite completion")
		}
	}
	fmt.Println("COMPLETION_CONSUMER_OK")
}
