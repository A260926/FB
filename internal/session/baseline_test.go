package session_test

import (
	"example.com/workbench/internal/session"
	"path/filepath"
	"strings"
	"syscall"
	"testing"
	"time"
)

func wait(t *testing.T, s *session.Session, p func(session.Snapshot) bool) session.Snapshot {
	t.Helper()
	deadline := time.Now().Add(4 * time.Second)
	for time.Now().Before(deadline) {
		v := s.Snapshot()
		if p(v) {
			return v
		}
		time.Sleep(5 * time.Millisecond)
	}
	t.Fatalf("state timeout: %+v", s.Snapshot())
	return session.Snapshot{}
}
func TestBaselineRealTerminal(t *testing.T) {
	root, err := filepath.Abs("../..")
	if err != nil {
		t.Fatal(err)
	}
	s, err := session.Open(filepath.Join(root, "build/workbench"), filepath.Join(root, "build/actor"))
	if err != nil {
		t.Fatal(err)
	}
	defer s.Close()
	ready := wait(t, s, func(p session.Snapshot) bool { return p.BrokerPID > 0 })
	if ready.ForegroundPGID != ready.BrokerPID {
		t.Fatalf("initial foreground: %+v", ready)
	}
	if err := s.Run(); err != nil {
		t.Fatal(err)
	}
	running := wait(t, s, func(p session.Snapshot) bool {
		return len(p.Jobs) == 1 && strings.Contains(p.Output, "READY role=reader")
	})
	actualGroup, err := syscall.Getpgid(running.Jobs[0].Members[0].PID)
	if err != nil {
		t.Fatal(err)
	}
	if running.Jobs[0].PGID != actualGroup || len(running.Jobs[0].Members) != 1 || running.Jobs[0].Members[0].PID == ready.BrokerPID {
		t.Fatalf("real child and shared current group: %+v", running)
	}
	if err := s.Input("status\n"); err != nil {
		t.Fatal(err)
	}
	wait(t, s, func(p session.Snapshot) bool { return strings.Contains(p.Output, "READ role=reader") })
	if err := s.Input("exit 7\n"); err != nil {
		t.Fatal(err)
	}
	ended := wait(t, s, func(p session.Snapshot) bool { return len(p.Jobs) == 1 && p.Jobs[0].State == "exited" })
	if ended.Jobs[0].Members[0].ExitCode != 7 {
		t.Fatalf("exit: %+v", ended)
	}
	ended.Jobs[0].Members[0].PID = -1
	if s.Snapshot().Jobs[0].Members[0].PID < 0 {
		t.Fatal("snapshot aliases application state")
	}
	if err := s.Close(); err != nil {
		t.Fatal(err)
	}
	if !s.Snapshot().Closed {
		t.Fatal("broker was not reaped")
	}
	t.Logf("PTY_BASELINE broker=%d child=%d foreground=%d read=true exit=7 closed=true", ready.BrokerPID, running.Jobs[0].Members[0].PID, ready.ForegroundPGID)
}
