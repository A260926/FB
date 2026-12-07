// Command jobcontrol drives the real Session job-control API against the
// fixed actor and writes the observed lifecycle to out/jobcontrol.json.
//
// It demonstrates one two-member job (reader + worker) being started in the
// foreground, suspended as a whole group, resumed with terminal handoff, and
// finally terminated through the terminal line discipline (Ctrl-C). The four
// recorded job states are exactly running -> stopped -> running -> exited,
// and the controlling terminal is reclaimed by the broker at the end.
package main

import (
	"encoding/json"
	"flag"
	"fmt"
	"os"
	"path/filepath"
	"syscall"
	"time"

	"example.com/workbench/internal/session"
)

type report struct {
	JobID             string   `json:"jobID"`
	PGID              int      `json:"pgid"`
	States            []string `json:"states"`
	TerminalReclaimed bool     `json:"terminalReclaimed"`
}

func fail(err error) {
	if err != nil {
		panic(err)
	}
}

func findJob(s *session.Snapshot, id string) *session.Job {
	for i := range s.Jobs {
		if s.Jobs[i].ID == id {
			return &s.Jobs[i]
		}
	}
	return nil
}

// waitState polls the real aggregated wait results until the job reaches want.
func waitState(s *session.Session, id, want string, deadline time.Duration) session.Job {
	end := time.Now().Add(deadline)
	var last session.Snapshot
	for time.Now().Before(end) {
		last = s.Snapshot()
		if j := findJob(&last, id); j != nil && j.State == want {
			return *j
		}
		time.Sleep(5 * time.Millisecond)
	}
	fmt.Fprintf(os.Stderr, "timeout waiting for job %s state %q; last=%+v\n", id, want, last)
	os.Exit(1)
	return session.Job{}
}

func main() {
	outPath := flag.String("out", "out/jobcontrol.json", "path for the JSON lifecycle report")
	workbench := flag.String("workbench", "build/workbench", "workbench broker executable")
	actor := flag.String("actor", "build/actor", "fixed actor executable")
	flag.Parse()

	s, err := session.Open(*workbench, *actor)
	fail(err)
	defer s.Close()

	// Broker ready and owning its terminal.
	deadline := time.Now().Add(10 * time.Second)
	for time.Now().Before(deadline) {
		p := s.Snapshot()
		if p.BrokerPID > 0 && p.ForegroundPGID == p.BrokerPID {
			break
		}
		time.Sleep(5 * time.Millisecond)
	}

	id, err := s.StartJob([]string{"reader", "worker"}, true)
	fail(err)
	fmt.Printf("started two-member job %s\n", id)

	states := make([]string, 0, 4)

	j := waitState(s, id, "running", 10*time.Second)
	if s.Snapshot().ForegroundPGID != j.PGID {
		fmt.Fprintf(os.Stderr, "foreground not handed over: fg=%d pgid=%d\n", s.Snapshot().ForegroundPGID, j.PGID)
		os.Exit(1)
	}
	states = append(states, "running")

	fail(s.Suspend(id))
	j = waitState(s, id, "stopped", 10*time.Second)
	for _, m := range j.Members {
		if m.State != "stopped" || m.StopSignal != int(syscall.SIGSTOP) {
			fmt.Fprintf(os.Stderr, "member %d not stopped by SIGSTOP: %+v\n", m.PID, m)
			os.Exit(1)
		}
	}
	states = append(states, "stopped")

	fail(s.Foreground(id))
	j = waitState(s, id, "running", 10*time.Second)
	states = append(states, "running")

	// Ctrl-C travels through the PTY line discipline to the whole foreground
	// group; both members die by SIGINT and the job becomes exited.
	fail(s.Input("\x03"))
	j = waitState(s, id, "exited", 10*time.Second)
	states = append(states, "exited")

	final := s.Snapshot()
	reclaimed := final.BrokerPID > 0 && final.ForegroundPGID == final.BrokerPID

	rep := report{
		JobID:             id,
		PGID:              j.PGID,
		States:            states,
		TerminalReclaimed: reclaimed,
	}
	if err := os.MkdirAll(filepath.Dir(*outPath), 0o755); err != nil {
		panic(err)
	}
	data, err := json.MarshalIndent(rep, "", "  ")
	fail(err)
	fail(os.WriteFile(*outPath, append(data, '\n'), 0o644))
	fmt.Printf("JOB_CONTROL_EXAMPLE jobID=%s pgid=%d states=%s terminalReclaimed=%v wrote=%s\n",
		rep.JobID, rep.PGID, fmt.Sprint(states), rep.TerminalReclaimed, *outPath)
}
