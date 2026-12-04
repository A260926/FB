// Command fuzzsession_demo runs the bundled harmless FuzzEcho target through
// one keyed fuzzing session and prints its single summary line on success.
package main

import (
	"context"
	"fmt"
	"os"
	"path/filepath"

	"github.com/mvrahden/go-test/internal/gotestrunner"
)

func main() {
	dir, err := filepath.Abs("task_support/benign")
	if err != nil {
		fatal(err)
	}
	session := gotestrunner.StartFuzzSession(context.Background(), gotestrunner.FuzzRunConfig{
		Jobs:       1,
		BuildFlags: []string{"-fuzztime=20x", "-parallel=1"},
	}, nil)
	if _, err := session.Submit("echo", gotestrunner.FuzzTarget{Package: ".", Dir: dir, Func: "FuzzEcho", Suite: "Echo"}); err != nil {
		fatal(err)
	}
	result := session.Wait()
	generations := len(result.Attempts)
	exit := 0
	for _, a := range result.Attempts {
		if code := a.Outcome.EffectiveExitCode(); code > exit {
			exit = code
		}
	}
	if generations != 1 || exit != 0 {
		fatal(fmt.Errorf("fuzz-session generations=%d exit=%d", generations, exit))
	}
	fmt.Printf("fuzz-session generations=%d exit=%d\n", generations, exit)
}

func fatal(err error) {
	fmt.Fprintln(os.Stderr, err)
	os.Exit(1)
}
