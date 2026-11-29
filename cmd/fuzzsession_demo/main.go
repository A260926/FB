// Command fuzzsession_demo runs the bundled benign FuzzEcho through the keyed
// fuzzing controller: one Submit, one Wait, and a summary line on success.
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
		fail(err)
	}
	session := gotestrunner.StartFuzzSession(context.Background(), gotestrunner.FuzzRunConfig{
		Jobs:       1,
		BuildFlags: []string{"-fuzztime=20x", "-parallel=1"},
	}, nil)
	ticket, err := session.Submit("demo", gotestrunner.FuzzTarget{
		Package: ".", Dir: dir, Func: "FuzzEcho", Suite: "Echo",
	})
	if err != nil {
		fail(err)
	}
	result := session.Wait()
	if len(result.Attempts) != 1 {
		fail(fmt.Errorf("got %d outcomes, want 1", len(result.Attempts)))
	}
	got := result.Attempts[0]
	if got.Attempt != ticket || got.Superseded || got.Outcome.Skipped || got.Outcome.EffectiveExitCode() != 0 || got.Outcome.Execs < 20 {
		fail(fmt.Errorf("unexpected outcome: %+v", got))
	}
	fmt.Printf("fuzz-session generations=%d exit=%d\n", len(result.Attempts), got.Outcome.EffectiveExitCode())
}

func fail(err error) {
	fmt.Fprintln(os.Stderr, "fuzzsession-demo:", err)
	os.Exit(1)
}
