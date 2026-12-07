package broker

import (
	"io"
	"os"
	"path/filepath"
	"syscall"
	"testing"
	"time"

	"example.com/workbench/internal/protocol"
)

func TestClassifyWaitRaw(t *testing.T) {
	cases := []struct {
		name     string
		w        uint32
		kind     string
		stopSig  int
		exitCode int
		exitSig  int
	}{
		{"exit-7", (7 << 8) | 0x00, waitExited, 0, 7, 0},
		{"exit-0", 0x0000, waitExited, 0, 0, 0},
		{"sigint", 0x0002, waitExited, 0, -1, int(syscall.SIGINT)},
		{"sigquit-core", 0x0083, waitExited, 0, -1, int(syscall.SIGQUIT)},
		{"stop-sigstop", (uint32(syscall.SIGSTOP) << 8) | 0x7f, waitStopped, int(syscall.SIGSTOP), 0, 0},
		{"stop-sigtstp", (uint32(syscall.SIGTSTP) << 8) | 0x7f, waitStopped, int(syscall.SIGTSTP), 0, 0},
		{"stop-sigttin", (uint32(syscall.SIGTTIN) << 8) | 0x7f, waitStopped, int(syscall.SIGTTIN), 0, 0},
		{"continue-darwin", (uint32(syscall.SIGCONT) << 8) | 0x7f, waitContinued, 0, 0, 0},
		{"continue-linux", 0xffff, waitContinued, 0, 0, 0},
	}
	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			kind, stopSig, code, sig := classifyWait(tc.w)
			if kind != tc.kind || stopSig != tc.stopSig || code != tc.exitCode || sig != tc.exitSig {
				t.Fatalf("classifyWait(%#x) = (%q,%d,%d,%d), want (%q,%d,%d,%d)",
					tc.w, kind, stopSig, code, sig, tc.kind, tc.stopSig, tc.exitCode, tc.exitSig)
			}
		})
	}
}

func waitJobState(t *testing.T, m *Manager, id string, want func(*job) bool, deadline time.Duration) *job {
	t.Helper()
	end := time.Now().Add(deadline)
	for time.Now().Before(end) {
		m.mu.Lock()
		j := m.jobs[id]
		if j != nil && want(j) {
			m.mu.Unlock()
			return j
		}
		m.mu.Unlock()
		time.Sleep(5 * time.Millisecond)
	}
	m.mu.Lock()
	j := m.jobs[id]
	m.mu.Unlock()
	t.Fatalf("job %s did not reach condition; job=%+v", id, j)
	return nil
}

// TestManagerRealGroupLifecycle drives the Manager with the real actor but no
// PTY: it verifies group creation, whole-group SIGSTOP/SIGCONT and raw wait
// classification/reaping in-process. The terminal/line-discipline behaviour is
// covered by the session target tests.
func TestManagerRealGroupLifecycle(t *testing.T) {
	root, err := filepath.Abs("../..")
	if err != nil {
		t.Fatal(err)
	}
	actor := filepath.Join(root, "build", "actor")
	if _, err := os.Stat(actor); err != nil {
		t.Skip("build/actor missing; run scripts/build.sh first")
	}
	evR, evW, err := os.Pipe()
	if err != nil {
		t.Fatal(err)
	}
	defer evR.Close()
	defer evW.Close()
	go io.Copy(io.Discard, evR)

	m := NewManager(actor, evW)
	m.Start()
	defer m.Shutdown()

	rep := m.Handle(protocol.Command{ReqID: "r1", Op: "start", ID: "grp", Roles: []string{"worker", "worker"}, Foreground: false})
	if !rep.OK {
		t.Fatalf("start rejected: %+v", rep)
	}
	j := waitJobState(t, m, "grp", func(j *job) bool { return len(j.members) == 2 }, 5*time.Second)
	if j.pgid != j.members[0].pid {
		t.Fatalf("PGID %d != leader PID %d", j.pgid, j.members[0].pid)
	}
	for _, mm := range j.members {
		g, err := syscall.Getpgid(mm.pid)
		if err != nil {
			t.Fatalf("Getpgid(%d): %v", mm.pid, err)
		}
		if g != j.pgid {
			t.Fatalf("member %d pgid=%d want %d", mm.pid, g, j.pgid)
		}
		if mm.state != memberRunning {
			t.Fatalf("member %d initial state=%s", mm.pid, mm.state)
		}
	}

	if rep := m.Action(protocol.Command{ReqID: "r2", Op: "suspend", ID: "grp"}); !rep.OK {
		t.Fatalf("suspend rejected: %+v", rep)
	}
	waitJobState(t, m, "grp", func(j *job) bool {
		for _, mm := range j.members {
			if mm.state != memberStopped || mm.stopSig != int(syscall.SIGSTOP) {
				return false
			}
		}
		return true
	}, 5*time.Second)

	if rep := m.Action(protocol.Command{ReqID: "r3", Op: "background", ID: "grp"}); !rep.OK {
		t.Fatalf("background/resume rejected: %+v", rep)
	}
	waitJobState(t, m, "grp", func(j *job) bool {
		for _, mm := range j.members {
			if mm.state != memberRunning || mm.stopSig != 0 {
				return false
			}
		}
		return true
	}, 5*time.Second)

	// Whole-group signal from the test side; the Manager reaper owns wait.
	if err := syscall.Kill(-j.pgid, syscall.SIGINT); err != nil {
		t.Fatal(err)
	}
	waitJobState(t, m, "grp", func(j *job) bool {
		return j.allReapedLocked() && aggregateState(j) == "exited"
	}, 5*time.Second)
	for _, mm := range j.members {
		if mm.code != -1 || mm.sig != int(syscall.SIGINT) {
			t.Fatalf("member %d exit code=%d sig=%d", mm.pid, mm.code, mm.sig)
		}
		if err := syscall.Kill(mm.pid, 0); err != syscall.ESRCH {
			t.Fatalf("member %d still exists after reap: %v", mm.pid, err)
		}
	}

	// Actions on a fully reaped job must be rejected without signalling.
	if rep := m.Action(protocol.Command{ReqID: "r4", Op: "suspend", ID: "grp"}); rep.OK || rep.Code != codeExited {
		t.Fatalf("exited action reply=%+v want code=%s", rep, codeExited)
	}
}

func TestManagerFailedLaunchRollback(t *testing.T) {
	evR, evW, err := os.Pipe()
	if err != nil {
		t.Fatal(err)
	}
	defer evR.Close()
	defer evW.Close()
	go io.Copy(io.Discard, evR)
	m := NewManager(filepath.Join(t.TempDir(), "no-actor"), evW)
	m.Start()
	defer m.Shutdown()

	rep := m.Handle(protocol.Command{ReqID: "f1", Op: "start", ID: "bad", Roles: []string{"reader"}, Foreground: true})
	if rep.OK || rep.Code != codeLaunch {
		t.Fatalf("failed launch reply=%+v want %s", rep, codeLaunch)
	}
	m.mu.Lock()
	_, exists := m.jobs["bad"]
	m.mu.Unlock()
	if exists {
		t.Fatal("failed job remained in manager table")
	}
}
