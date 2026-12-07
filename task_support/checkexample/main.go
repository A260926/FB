package main

import (
	"encoding/json"
	"fmt"
	"os"
)

type result struct {
	Accepted  string `json:"accepted"`
	Limited   string `json:"limited"`
	Resource  string `json:"resource"`
	Used      uint64 `json:"used"`
	Requested uint64 `json:"requested"`
}

func main() {
	if len(os.Args) != 2 {
		panic("output path required")
	}
	p, e := os.ReadFile(os.Args[1])
	if e != nil {
		panic(e)
	}
	var r result
	if e = json.Unmarshal(p, &r); e != nil {
		panic(e)
	}
	if r != (result{"ABCDEFGHIJKLMNOP", "ABCDEFGH", "output", 8, 8}) {
		panic(fmt.Sprintf("unexpected example output %+v", r))
	}
	fmt.Println("XZ_BUDGET_EXAMPLE_OK")
}
