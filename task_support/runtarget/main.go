// Run future task tests through the real Go test tool; absent or skipped tests fail.
package main

import (
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"os"
	"os/exec"
	"regexp"
)

func fail(err error) {
	fmt.Fprintln(os.Stderr, err)
	os.Exit(1)
}

func main() {
	info, err := os.Stat("deadline_commit_test.go")
	if err != nil || info.Size() == 0 {
		fail(fmt.Errorf("deadline_commit_test.go must exist and contain target tests"))
	}
	list := exec.Command("go", "test", "-list", "^TestWriteDeadlineCommit", ".")
	listed, err := list.CombinedOutput()
	os.Stdout.Write(listed)
	if err != nil {
		fail(err)
	}
	names := regexp.MustCompile(`(?m)^TestWriteDeadlineCommit[A-Za-z0-9_]*$`).FindAll(listed, -1)
	if len(names) == 0 {
		fail(fmt.Errorf("no TestWriteDeadlineCommit tests were listed"))
	}
	cmd := exec.Command("go", "test", "-json", "-count=1", "-timeout=60s", "-run", "^TestWriteDeadlineCommit", ".")
	var output bytes.Buffer
	cmd.Stdout = &output
	cmd.Stderr = os.Stderr
	err = cmd.Run()
	decoder := json.NewDecoder(&output)
	passed := map[string]bool{}
	for {
		var event struct{ Action, Test, Output string }
		decodeErr := decoder.Decode(&event)
		if decodeErr == io.EOF {
			break
		}
		if decodeErr != nil {
			fail(decodeErr)
		}
		fmt.Print(event.Output)
		if event.Action == "pass" {
			passed[event.Test] = true
		}
	}
	if err != nil {
		fail(err)
	}
	for _, name := range names {
		if !passed[string(name)] {
			fail(fmt.Errorf("target test did not pass (including skip): %s", name))
		}
	}
	fmt.Printf("TARGET_TESTS_PASSED=%d\n", len(names))
	baseline := exec.Command("go", "test", "-v", "-count=1", "-timeout=90s", "-run", "^(TestSendData_Small|TestManyStreams|TestHalfClose|TestWriteDeadline|TestWriteDeadline_BlockedWrite|TestSession_ConnectionWriteTimeout)$", ".")
	baseline.Stdout, baseline.Stderr = os.Stdout, os.Stderr
	if err := baseline.Run(); err != nil {
		fail(err)
	}
}
