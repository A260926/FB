package main

import (
	"fmt"

	"github.com/google/gofuzz"
)

type field struct{ Value string }
type sample struct {
	Nested field
	Count  int
}

func main() {
	const trusted = "display"
	customCalls := 0
	fuzzer := fuzz.NewWithSeed(41).NilChance(0)
	fuzzer.Funcs(
		func(value *field, _ fuzz.Continue) { customCalls++; value.Value = trusted },
		func(value *sample, c fuzz.Continue) { c.Fuzz(&value.Nested); value.Count = 7 },
	)
	var result sample
	fuzzer.Fuzz(&result)
	if customCalls != 1 || result.Nested.Value != trusted || result.Count != 7 {
		panic("callback dispatch")
	}
	fmt.Println("BASELINE_GOFUZZ nested=display callbacks=1")
}
