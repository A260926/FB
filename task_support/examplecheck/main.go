package main

import (
	"encoding/json"
	"fmt"
	"os"
	"reflect"
)

func main() {
	if len(os.Args) != 2 {
		panic("example output path required")
	}
	data, err := os.ReadFile(os.Args[1])
	if err != nil {
		panic(err)
	}
	var v struct {
		JobID             string   `json:"jobID"`
		PGID              int      `json:"pgid"`
		States            []string `json:"states"`
		TerminalReclaimed bool     `json:"terminalReclaimed"`
	}
	if err = json.Unmarshal(data, &v); err != nil {
		panic(err)
	}
	if v.JobID == "" || v.PGID <= 0 || !v.TerminalReclaimed || !reflect.DeepEqual(v.States, []string{"running", "stopped", "running", "exited"}) {
		panic("example has no full observed lifecycle")
	}
	fmt.Println("EXAMPLE_JOBCONTROL fresh=true lifecycle=running,stopped,running,exited reclaimed=true")
}
