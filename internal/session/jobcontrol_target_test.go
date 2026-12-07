package session_test

import (
	"encoding/json"
	"errors"
	"fmt"
	"net/http"
	"net/http/httptest"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"sync"
	"syscall"
	"testing"
	"time"

	"example.com/workbench/internal/session"
	"example.com/workbench/internal/web"
	"example.com/workbench/task_support/taskcheck"
)

// --- shared helpers for the job-control target groups ---

func jcRoot(t *testing.T) string {
	t.Helper()
	root, err := filepath.Abs("../..")
	if err != nil {
		t.Fatal(err)
	}
	return root
}

func jcOpen(t *testing.T, c *taskcheck.C, fixture string) *session.Session {
	t.Helper()
	root := jcRoot(t)
	bin := filepath.Join(root, "build", "workbench")
	if fixture == "" {
		fixture = filepath.Join(root, "build", "actor")
	}
	s, err := session.Open(bin, fixture)
	if err != nil {
		c.Check(false, "session.Open(%s, %s): %v", bin, fixture, err)
		return nil
	}
	c.Check(true, "session.Open(%s, %s)", bin, fixture)
	t.Cleanup(func() { _ = s.Close() })
	return s
}

func jcJSON(v any) string {
	b, err := json.Marshal(v)
	if err != nil {
		return fmt.Sprintf("%v", v)
	}
	return string(b)
}

// jcAwait polls the real Snapshot until pred holds or the deadline expires;
// deadline failures are recorded through taskcheck.Check (never sleeps as
// proof of a kernel state).
func jcAwait(c *taskcheck.C, s *session.Session, desc string, timeout time.Duration, pred func(session.Snapshot) bool) session.Snapshot {
	deadline := time.Now().Add(timeout)
	var last session.Snapshot
	for time.Now().Before(deadline) {
		last = s.Snapshot()
		if pred(last) {
			return last
		}
		time.Sleep(5 * time.Millisecond)
	}
	c.Check(false, "%s: deadline exceeded; snapshot=%s", desc, jcJSON(last))
	return last
}

func jcJob(p session.Snapshot, id string) (session.Job, bool) {
	for _, j := range p.Jobs {
		if j.ID == id {
			return j, true
		}
	}
	return session.Job{}, false
}

func jcAllMembers(j session.Job, state string, sig int) bool {
	if len(j.Members) == 0 {
		return false
	}
	for _, m := range j.Members {
		if m.State != state {
			return false
		}
		switch state {
		case "stopped":
			if m.StopSignal != sig {
				return false
			}
		case "exited":
			if m.Signal != sig {
				return false
			}
		}
	}
	return true
}

// jcPSState reads the kernel process state column independently of the
// broker's wait results: stopped processes show a leading "T". It returns
// ok=false when ps is unavailable in the execution environment; the
// broker-aggregated wait4 states remain the authoritative kernel evidence.
func jcPSState(pid int) (string, bool) {
	out, err := exec.Command("ps", "-o", "stat=", "-p", fmt.Sprintf("%d", pid)).Output()
	if err != nil {
		return "", false
	}
	return strings.TrimSpace(string(out)), true
}

// jcCheckStoppedKernel cross-checks the stopped state via ps when available.
func jcCheckStoppedKernel(t *testing.T, c *taskcheck.C, pid int, what string) {
	t.Helper()
	if st, ok := jcPSState(pid); ok {
		c.Check(strings.HasPrefix(st, "T"), "%s pid=%d kernel-stopped via ps stat=%q", what, pid, st)
	} else {
		t.Logf("ps unavailable; broker wait-status is the kernel evidence for %s pid=%d", what, pid)
	}
}

func jcCheckNotStoppedKernel(t *testing.T, c *taskcheck.C, pid int, what string) {
	t.Helper()
	if st, ok := jcPSState(pid); ok {
		c.Check(!strings.HasPrefix(st, "T"), "%s pid=%d not stopped via ps stat=%q", what, pid, st)
	} else {
		t.Logf("ps unavailable; broker wait-status is the kernel evidence for %s pid=%d", what, pid)
	}
}

func jcAlive(pid int) bool { return syscall.Kill(pid, 0) == nil }

func jcHTTP(h http.Handler, method, path, body string) *httptest.ResponseRecorder {
	var r *http.Request
	if body != "" {
		r = httptest.NewRequest(method, path, strings.NewReader(body))
		r.Header.Set("Content-Type", "application/json")
	} else {
		r = httptest.NewRequest(method, path, nil)
	}
	w := httptest.NewRecorder()
	h.ServeHTTP(w, r)
	return w
}

var jcReadyPred = func(p session.Snapshot) bool {
	return p.BrokerPID > 0 && p.ForegroundPGID == p.BrokerPID
}

// TestJobTerminalOwnership verifies single-terminal ownership handoff, the
// kernel SIGTTIN stop of a background two-member group, line-discipline
// Ctrl-Z/Ctrl-C reaching the whole foreground group, terminal reclamation and
// HTTP route behaviour against the same aggregated state.
func TestJobTerminalOwnership(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		s := jcOpen(t, c, "")
		if s == nil {
			return
		}
		ready := jcAwait(c, s, "broker ready and owns terminal", 20*time.Second, jcReadyPred)
		c.Check(ready.BrokerPID > 0 && ready.ForegroundPGID == ready.BrokerPID,
			"initial foreground PGID %d must equal broker PID %d", ready.ForegroundPGID, ready.BrokerPID)

		// Keeper: one foreground worker that never reads the terminal.
		keeper, err := s.StartJob([]string{"worker"}, true)
		c.Check(err == nil && keeper != "", "StartJob keeper: id=%q err=%v", keeper, err)
		kp := jcAwait(c, s, "keeper foreground running", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, keeper)
			return ok && j.State == "running" && len(j.Members) == 1 &&
				j.Members[0].State == "running" && p.ForegroundPGID == j.PGID
		})
		kj, ok := jcJob(kp, keeper)
		c.Check(ok, "keeper present in snapshot")
		if ok {
			c.Check(kj.PGID == kj.Members[0].PID, "keeper PGID %d == leader PID %d", kj.PGID, kj.Members[0].PID)
			g, err := syscall.Getpgid(kj.Members[0].PID)
			c.Check(err == nil && g == kj.PGID, "keeper kernel PGID=%d want %d err=%v", g, kj.PGID, err)
		}

		// Background two-member job: the reader's terminal read must make the
		// kernel stop the ENTIRE group with SIGTTIN.
		bg, err := s.StartJob([]string{"reader", "worker"}, false)
		c.Check(err == nil && bg != "" && bg != keeper, "StartJob background pair: id=%q err=%v", bg, err)
		bp := jcAwait(c, s, "background pair receives SIGTTIN as a group", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, bg)
			return ok && j.State == "stopped" && len(j.Members) == 2 &&
				jcAllMembers(j, "stopped", int(syscall.SIGTTIN))
		})
		bj, ok := jcJob(bp, bg)
		c.Check(ok && len(bj.Members) == 2, "background job has two ordered members: %+v", bj)
		if ok && len(bj.Members) == 2 {
			c.Check(bj.PGID == bj.Members[0].PID, "background PGID %d == first member PID %d", bj.PGID, bj.Members[0].PID)
			for _, m := range bj.Members {
				g, e := syscall.Getpgid(m.PID)
				c.Check(e == nil && g == bj.PGID, "member pid=%d kernel pgid=%d want %d err=%v", m.PID, g, bj.PGID, e)
				jcCheckStoppedKernel(t, c, m.PID, "SIGTTIN member")
			}
			c.Check(bp.ForegroundPGID == kj.PGID,
				"background job must not steal terminal: fg=%d keeperPGID=%d", bp.ForegroundPGID, kj.PGID)

			// The actor's own READY report carries tcgetpgrp at startup; wait
			// for the output bytes to be collected, then verify it observed
			// the keeper's group as foreground.
			readerReady := fmt.Sprintf("READY role=reader pid=%d", bj.Members[0].PID)
			jcAwait(c, s, "background reader READY output collected", 10*time.Second, func(p session.Snapshot) bool {
				return strings.Contains(p.Output, readerReady)
			})
			readyLine := regexp.MustCompile(fmt.Sprintf(`READY role=reader pid=%d pgid=\d+ fg=(-?\d+)`, bj.Members[0].PID))
			m := readyLine.FindStringSubmatch(s.Snapshot().Output)
			c.Check(m != nil, "reader READY line with fg report present in output")
			if m != nil {
				c.Check(m[1] == fmt.Sprintf("%d", kj.PGID), "reader observed foreground fg=%s want keeper %d", m[1], kj.PGID)
			}
		}

		// Foreground handoff through the public Session API.
		c.Check(s.Foreground(bg) == nil, "Foreground(bg) accepted")
		fp := jcAwait(c, s, "background pair handed terminal and continued", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, bg)
			return ok && jcAllMembers(j, "running", 0) && p.ForegroundPGID == j.PGID
		})
		fj, _ := jcJob(fp, bg)
		c.Check(fp.ForegroundPGID == fj.PGID && fj.PGID > 0, "ForegroundPGID %d == job PGID %d", fp.ForegroundPGID, fj.PGID)

		// Existing input channel delivers a line to the foreground reader.
		c.Check(s.Input("status\n") == nil, "Input(status\\n)")
		jcAwait(c, s, "foreground reader reports READ", 15*time.Second, func(p session.Snapshot) bool {
			return strings.Contains(p.Output, "READ role=reader")
		})

		// Ctrl-Z byte goes through the line discipline: SIGTSTP reaches the
		// whole current foreground group, then the broker reclaims the tty.
		c.Check(s.Input("\x1a") == nil, "Input(Ctrl-Z)")
		zp := jcAwait(c, s, "Ctrl-Z stops whole foreground group with SIGTSTP and reclaims terminal", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, bg)
			return ok && jcAllMembers(j, "stopped", int(syscall.SIGTSTP)) &&
				p.ForegroundPGID == ready.BrokerPID
		})
		zj, _ := jcJob(zp, bg)
		for _, m := range zj.Members {
			jcCheckStoppedKernel(t, c, m.PID, "Ctrl-Z member")
		}

		// Background resumes a stopped group without the terminal; the
		// restarted background read must again be stopped by the kernel with
		// SIGTTIN for the whole group.
		c.Check(s.Background(bg) == nil, "Background(bg) after Ctrl-Z")
		tp := jcAwait(c, s, "background resume leads to real SIGTTIN", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, bg)
			return ok && jcAllMembers(j, "stopped", int(syscall.SIGTTIN))
		})
		c.Check(tp.ForegroundPGID == ready.BrokerPID, "background resume keeps broker on terminal: fg=%d", tp.ForegroundPGID)

		// Foreground again, then Ctrl-C: line discipline SIGINT to both
		// members, signaled exits, terminal reclaimed.
		c.Check(s.Foreground(bg) == nil, "Foreground(bg) second handoff")
		jcAwait(c, s, "pair running before Ctrl-C", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, bg)
			return ok && jcAllMembers(j, "running", 0) && p.ForegroundPGID == j.PGID
		})
		c.Check(s.Input("\x03") == nil, "Input(Ctrl-C)")
		ep := jcAwait(c, s, "Ctrl-C exits whole group with SIGINT and reclaims", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, bg)
			return ok && j.State == "exited" && jcAllMembers(j, "exited", int(syscall.SIGINT)) &&
				p.ForegroundPGID == ready.BrokerPID
		})
		ej, _ := jcJob(ep, bg)
		for _, m := range ej.Members {
			c.Check(m.State == "exited" && m.ExitCode == -1 && m.Signal == int(syscall.SIGINT),
				"Ctrl-C member pid=%d result=%+v", m.PID, m)
			c.Check(!jcAlive(m.PID), "Ctrl-C member pid=%d is gone", m.PID)
		}

		// The unrelated keeper group must never have been signalled.
		kp2 := s.Snapshot()
		kj2, ok := jcJob(kp2, keeper)
		c.Check(ok && kj2.State == "running" && len(kj2.Members) == 1 && kj2.Members[0].State == "running",
			"keeper survived all terminal signals: %+v ok=%v", kj2, ok)
		if ok {
			c.Check(jcAlive(kj2.Members[0].PID), "keeper pid=%d alive", kj2.Members[0].PID)
		}

		// HTTP routes expose the same state as the direct Session API.
		h := web.Handler(s)
		w := jcHTTP(h, http.MethodGet, "/", "")
		c.Check(w.Code == http.StatusOK &&
			strings.Contains(w.Body.String(), "/api/jobs") &&
			strings.Contains(w.Body.String(), "/api/input") &&
			strings.Contains(w.Body.String(), "Ctrl-C") &&
			strings.Contains(w.Body.String(), "Ctrl-Z"),
			"page served with job/input routes and Ctrl buttons (status=%d)", w.Code)

		w = jcHTTP(h, http.MethodGet, "/api/snapshot", "")
		c.Check(w.Code == http.StatusOK, "GET /api/snapshot status=%d", w.Code)
		var httpSnap session.Snapshot
		c.Check(json.Unmarshal(w.Body.Bytes(), &httpSnap) == nil, "snapshot JSON decodes")
		c.Check(httpSnap.BrokerPID == kp2.BrokerPID && len(httpSnap.Jobs) == len(kp2.Jobs),
			"HTTP snapshot sees same broker/jobs as direct API: http=%d/%d direct=%d/%d",
			httpSnap.BrokerPID, len(httpSnap.Jobs), kp2.BrokerPID, len(kp2.Jobs))

		// Invalid plans are 400 and launch nothing.
		for _, body := range []string{
			`{"roles":["nope"],"foreground":false}`,
			`{"roles":[]}`,
			`{"roles":["reader","worker","reader"]}`,
			`{not-json`,
		} {
			w = jcHTTP(h, http.MethodPost, "/api/jobs", body)
			c.Check(w.Code == http.StatusBadRequest, "invalid plan body=%s -> %d (body=%s)", body, w.Code, w.Body.String())
		}
		c.Check(len(s.Snapshot().Jobs) == len(kp2.Jobs), "invalid HTTP plans created no jobs")

		// Unknown and terminated job actions are 409; method/route errors.
		w = jcHTTP(h, http.MethodPost, "/api/jobs/does-not-exist/foreground", "")
		c.Check(w.Code == http.StatusConflict, "unknown action -> 409 got %d", w.Code)
		w = jcHTTP(h, http.MethodPost, "/api/jobs/"+bg+"/foreground", "")
		c.Check(w.Code == http.StatusConflict, "exited job action -> 409 got %d", w.Code)
		w = jcHTTP(h, http.MethodPost, "/api/jobs/"+bg+"/suspend", "")
		c.Check(w.Code == http.StatusConflict, "exited suspend -> 409 got %d", w.Code)
		w = jcHTTP(h, http.MethodGet, "/api/jobs", "")
		c.Check(w.Code == http.StatusMethodNotAllowed, "GET /api/jobs -> 405 got %d", w.Code)
		w = jcHTTP(h, http.MethodPost, "/api/jobs/"+keeper+"/explode", "")
		c.Check(w.Code == http.StatusNotFound, "unknown action verb -> 404 got %d", w.Code)
	})
}

// TestJobKernelStates coordinates on real kernel wait states and independent
// ps evidence: member-only SIGSTOP, whole-group suspend/resume, the leader
// exiting first while a worker survives (group retained and addressable), and
// the surviving member finally signalled.
func TestJobKernelStates(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		s := jcOpen(t, c, "")
		if s == nil {
			return
		}
		ready := jcAwait(c, s, "broker ready", 20*time.Second, jcReadyPred)

		// selfstop leader stops itself with SIGSTOP (single member), worker runs.
		pid, err := s.StartJob([]string{"selfstop", "worker"}, true)
		c.Check(err == nil && pid != "", "StartJob partial pair: %v", err)
		pp := jcAwait(c, s, "member-only self SIGSTOP while worker runs", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, pid)
			return ok && len(j.Members) == 2 &&
				j.Members[0].State == "stopped" && j.Members[0].StopSignal == int(syscall.SIGSTOP) &&
				j.Members[1].State == "running" && j.State == "running" &&
				p.ForegroundPGID == j.PGID
		})
		pj, ok := jcJob(pp, pid)
		c.Check(ok && len(pj.Members) == 2, "partial job present: %+v", pj)
		if ok && len(pj.Members) == 2 {
			leader, worker := pj.Members[0], pj.Members[1]
			jcCheckStoppedKernel(t, c, leader.PID, "selfstop leader")
			jcCheckNotStoppedKernel(t, c, worker.PID, "worker")
			c.Check(jcAlive(leader.PID) && jcAlive(worker.PID), "both members alive")
		}

		// Suspend targets the whole group with kill(-pgid, SIGSTOP).
		c.Check(s.Suspend(pid) == nil, "Suspend(partial) accepted")
		sp := jcAwait(c, s, "whole partial group stopped SIGSTOP and terminal reclaimed", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, pid)
			return ok && jcAllMembers(j, "stopped", int(syscall.SIGSTOP)) &&
				p.ForegroundPGID == ready.BrokerPID
		})
		sj, _ := jcJob(sp, pid)
		for _, m := range sj.Members {
			jcCheckStoppedKernel(t, c, m.PID, "suspended member")
		}

		// Foreground hands terminal first and continues; stop causes clear.
		c.Check(s.Foreground(pid) == nil, "Foreground(partial) accepted")
		rp := jcAwait(c, s, "partial group resumed with stop signals cleared", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, pid)
			return ok && j.State == "running" &&
				j.Members[0].StopSignal == 0 && j.Members[1].StopSignal == 0 &&
				p.ForegroundPGID == j.PGID
		})
		rj, _ := jcJob(rp, pid)
		for _, m := range rj.Members {
			jcCheckNotStoppedKernel(t, c, m.PID, "resumed member")
		}

		// The actor's "stop\n" command stops only the leader again.
		c.Check(s.Input("stop\n") == nil, "Input(stop\\n)")
		jcAwait(c, s, "leader self-stops via stop command", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, pid)
			return ok && j.Members[0].State == "stopped" &&
				j.Members[0].StopSignal == int(syscall.SIGSTOP) &&
				j.Members[1].State == "running" && j.State == "running"
		})
		c.Check(s.Foreground(pid) == nil, "Foreground continues self-stopped leader")
		jcAwait(c, s, "leader resumed after stop command", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, pid)
			return ok && j.State == "running"
		})

		// Leader exits with code 4; the second member keeps the group alive.
		c.Check(s.Input("exit 4\n") == nil, "Input(exit 4\\n)")
		ep := jcAwait(c, s, "leader exited 4 while worker survives", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, pid)
			return ok && len(j.Members) == 2 &&
				j.Members[0].State == "exited" && j.Members[0].ExitCode == 4 && j.Members[0].Signal == 0 &&
				j.Members[1].State == "running" && j.State == "running" &&
				p.ForegroundPGID == j.PGID
		})
		ej, ok := jcJob(ep, pid)
		c.Check(ok && len(ej.Members) == 2, "leader-exit snapshot present: %+v", ej)
		if ok && len(ej.Members) == 2 {
			c.Check(!jcAlive(ej.Members[0].PID), "exited leader pid=%d reaped", ej.Members[0].PID)
			c.Check(jcAlive(ej.Members[1].PID), "surviving worker pid=%d alive", ej.Members[1].PID)
		}

		// The retained group is still addressable through its PGID.
		c.Check(s.Suspend(pid) == nil, "Suspend retained group (worker only live)")
		jcAwait(c, s, "surviving worker stopped", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, pid)
			return ok && j.Members[1].State == "stopped" &&
				j.Members[1].StopSignal == int(syscall.SIGSTOP)
		})
		c.Check(s.Foreground(pid) == nil, "Foreground retained group")
		jcAwait(c, s, "surviving worker running again", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, pid)
			return ok && j.Members[1].State == "running"
		})

		// Ctrl-C reaches the remaining live member; only now is the job exited.
		c.Check(s.Input("\x03") == nil, "Input(Ctrl-C) for remaining worker")
		xp := jcAwait(c, s, "partial job fully exited and terminal reclaimed", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, pid)
			return ok && j.State == "exited" && p.ForegroundPGID == ready.BrokerPID
		})
		xj, _ := jcJob(xp, pid)
		if len(xj.Members) == 2 {
			w := xj.Members[1]
			c.Check(w.State == "exited" && w.Signal == int(syscall.SIGINT) && w.ExitCode == -1,
				"surviving worker exit result=%+v", w)
		}
		again := s.Snapshot()
		j2, ok := jcJob(again, pid)
		c.Check(ok && j2.State == "exited" && len(j2.Members) == 2, "final exited snapshot retained: %+v", j2)
	})
}

// TestJobLifecycle covers validation, concurrent requests with interleaved
// wait notifications, duplicate/unknown/exited actions, snapshot isolation,
// failed launch rollback, HTTP-after-close and Close of stopped groups with
// full reap of every owned process.
func TestJobLifecycle(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		s := jcOpen(t, c, "")
		if s == nil {
			return
		}
		h := web.Handler(s)
		jcAwait(c, s, "broker ready", 20*time.Second, jcReadyPred)

		// Invalid plans through the public API launch nothing.
		_, err := s.StartJob(nil, false)
		c.Check(errors.Is(err, session.ErrInvalidPlan), "nil roles -> ErrInvalidPlan: %v", err)
		_, err = s.StartJob([]string{}, true)
		c.Check(errors.Is(err, session.ErrInvalidPlan), "empty roles -> ErrInvalidPlan: %v", err)
		_, err = s.StartJob([]string{"shell"}, false)
		c.Check(errors.Is(err, session.ErrInvalidPlan), "bad role -> ErrInvalidPlan: %v", err)
		_, err = s.StartJob([]string{"reader", "worker", "reader"}, false)
		c.Check(errors.Is(err, session.ErrInvalidPlan), "three roles -> ErrInvalidPlan: %v", err)
		c.Check(len(s.Snapshot().Jobs) == 0, "invalid plans published no jobs")

		// Concurrent starts from HTTP-independent direct callers.
		const n = 6
		ids := make([]string, n)
		errs := make([]error, n)
		var startWG sync.WaitGroup
		for i := 0; i < n; i++ {
			startWG.Add(1)
			go func(i int) {
				defer startWG.Done()
				ids[i], errs[i] = s.StartJob([]string{"worker"}, false)
			}(i)
		}
		startWG.Wait()
		seen := make(map[string]bool, n)
		for i := range ids {
			c.Check(errs[i] == nil && ids[i] != "", "concurrent start %d id=%q err=%v", i, ids[i], errs[i])
			c.Check(ids[i] != "" && !seen[ids[i]], "job id unique: %s", ids[i])
			seen[ids[i]] = true
		}
		jcAwait(c, s, "all concurrently started workers running", 20*time.Second, func(p session.Snapshot) bool {
			for _, id := range ids {
				j, ok := jcJob(p, id)
				if !ok || j.State != "running" || len(j.Members) != 1 || j.Members[0].State != "running" {
					return false
				}
			}
			return true
		})

		// Concurrent snapshot observers plus a burst of direct and HTTP actions.
		stopObservers := make(chan struct{})
		var obsWG sync.WaitGroup
		for k := 0; k < 4; k++ {
			obsWG.Add(1)
			go func() {
				defer obsWG.Done()
				for {
					select {
					case <-stopObservers:
						return
					default:
						_ = s.Snapshot()
						time.Sleep(2 * time.Millisecond)
					}
				}
			}()
		}
		var actWG sync.WaitGroup
		for i, id := range ids {
			actWG.Add(1)
			go func(i int, id string) {
				defer actWG.Done()
				for round := 0; round < 3; round++ {
					if round%2 == 0 {
						_ = s.Suspend(id)
					} else {
						w := jcHTTP(h, http.MethodPost, "/api/jobs/"+id+"/suspend", "")
						c.Check(w.Code == http.StatusNoContent, "concurrent HTTP suspend job %s round %d -> %d", id, round, w.Code)
					}
					time.Sleep(8 * time.Millisecond)
					if round%2 == 0 {
						_ = s.Foreground(id)
					} else {
						w := jcHTTP(h, http.MethodPost, "/api/jobs/"+id+"/foreground", "")
						c.Check(w.Code == http.StatusNoContent, "concurrent HTTP foreground job %s round %d -> %d", id, round, w.Code)
					}
					time.Sleep(8 * time.Millisecond)
				}
			}(i, id)
		}
		actWG.Wait()
		close(stopObservers)
		obsWG.Wait()

		// Returned snapshots must be independent containers.
		mut := s.Snapshot()
		if len(mut.Jobs) > 0 && len(mut.Jobs[0].Members) > 0 {
			mut.Jobs[0].ID = "MUTATED"
			mut.Jobs[0].Members[0].PID = -999
		}
		fresh := s.Snapshot()
		for _, id := range ids {
			j, ok := jcJob(fresh, id)
			c.Check(ok && j.ID == id && len(j.Members) == 1 && j.Members[0].PID > 0,
				"snapshot aliases application state for %s", id)
		}

		// Deterministic convergence after the interleaved burst.
		for _, id := range ids {
			c.Check(s.Suspend(id) == nil, "final suspend %s", id)
		}
		jcAwait(c, s, "all burst jobs stopped by SIGSTOP", 20*time.Second, func(p session.Snapshot) bool {
			for _, id := range ids {
				j, ok := jcJob(p, id)
				if !ok || !jcAllMembers(j, "stopped", int(syscall.SIGSTOP)) {
					return false
				}
			}
			return true
		})
		for _, id := range ids {
			c.Check(s.Background(id) == nil, "background-resume %s", id)
		}
		jcAwait(c, s, "all burst jobs running again", 20*time.Second, func(p session.Snapshot) bool {
			for _, id := range ids {
				j, ok := jcJob(p, id)
				if !ok || j.State != "running" {
					return false
				}
			}
			return true
		})

		// Duplicate suspend requests are accepted and converge.
		c.Check(s.Suspend(ids[0]) == nil, "duplicate suspend #1")
		c.Check(s.Suspend(ids[0]) == nil, "duplicate suspend #2")
		jcAwait(c, s, "duplicate-suspended job stopped", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, ids[0])
			return ok && jcAllMembers(j, "stopped", int(syscall.SIGSTOP))
		})
		c.Check(s.Foreground(ids[0]) == nil, "foreground after duplicate suspend")
		jcAwait(c, s, "duplicate job resumed", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, ids[0])
			return ok && j.State == "running"
		})

		// Unknown / empty ids return errors without signalling anything.
		c.Check(errors.Is(s.Foreground("unknown-job"), session.ErrNotFound), "unknown Foreground -> ErrNotFound")
		c.Check(errors.Is(s.Background(""), session.ErrNotFound), "empty Background -> ErrNotFound")
		c.Check(errors.Is(s.Suspend("no-such-job"), session.ErrNotFound), "unknown Suspend -> ErrNotFound")
		w := jcHTTP(h, http.MethodPost, "/api/jobs/missing/background", "")
		c.Check(w.Code == http.StatusConflict, "HTTP unknown -> 409 got %d", w.Code)

		// Exit one job through the terminal and confirm expired actions fail
		// (and never signal a reused numeric group).
		target := ids[1]
		c.Check(s.Foreground(target) == nil, "foreground target before exit")
		jcAwait(c, s, "target foreground running", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, target)
			return ok && j.State == "running" && p.ForegroundPGID == j.PGID
		})
		c.Check(s.Input("\x03") == nil, "Ctrl-C target")
		jcAwait(c, s, "target exited SIGINT", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, target)
			return ok && j.State == "exited" && jcAllMembers(j, "exited", int(syscall.SIGINT))
		})
		c.Check(errors.Is(s.Foreground(target), session.ErrExited), "exited Foreground -> ErrExited")
		c.Check(errors.Is(s.Background(target), session.ErrExited), "exited Background -> ErrExited")
		c.Check(errors.Is(s.Suspend(target), session.ErrExited), "exited Suspend -> ErrExited")
		w = jcHTTP(h, http.MethodPost, "/api/jobs/"+target+"/foreground", "")
		c.Check(w.Code == http.StatusConflict, "HTTP exited action -> 409 got %d", w.Code)

		// Sibling jobs remain owned and addressable.
		for i, id := range ids {
			if id == target {
				continue
			}
			j, ok := jcJob(s.Snapshot(), id)
			c.Check(ok && (j.State == "running" || j.State == "stopped"), "sibling %d (%s) unaffected state=%q", i, id, j.State)
		}

		// Failed executable launch: a missing fixture must fail, publish no
		// job and leave the broker on the terminal; the session still closes.
		badFixture := filepath.Join(t.TempDir(), "missing-actor")
		sb := jcOpen(t, c, badFixture)
		if sb != nil {
			jcAwait(c, s, "bad-fixture broker ready", 20*time.Second, jcReadyPred)
			idb, errb := sb.StartJob([]string{"reader", "worker"}, true)
			c.Check(errb != nil && idb == "", "missing fixture StartJob fails id=%q err=%v", idb, errb)
			bp := sb.Snapshot()
			c.Check(len(bp.Jobs) == 0, "failed launch published jobs: %s", jcJSON(bp.Jobs))
			c.Check(bp.ForegroundPGID == bp.BrokerPID, "terminal remains with broker after failed launch fg=%d broker=%d",
				bp.ForegroundPGID, bp.BrokerPID)
			_, errb2 := sb.StartJob([]string{"reader"}, false)
			c.Check(errb2 != nil, "second bad launch also fails")
			hb := web.Handler(sb)
			w = jcHTTP(hb, http.MethodPost, "/api/jobs", `{"roles":["reader"],"foreground":true}`)
			c.Check(w.Code == http.StatusInternalServerError || w.Code == http.StatusConflict,
				"HTTP bad launch status=%d", w.Code)
			c.Check(sb.Close() == nil, "bad-fixture session closes")
			c.Check(sb.Snapshot().Closed, "bad-fixture session Closed")
			_, errAfter := sb.StartJob([]string{"worker"}, false)
			c.Check(errors.Is(errAfter, session.ErrClosed), "StartJob after close -> ErrClosed: %v", errAfter)
			w = jcHTTP(hb, http.MethodPost, "/api/jobs", `{"roles":["worker"]}`)
			c.Check(w.Code == http.StatusConflict, "HTTP start after close -> 409 got %d", w.Code)
		}

		// Close a session while a real two-member group is stopped; Close must
		// continue, terminate and reap every owned member and the broker.
		stopID, err := s.StartJob([]string{"reader", "worker"}, true)
		c.Check(err == nil && stopID != "", "start close-job: %v", err)
		jcAwait(c, s, "close-job foreground running", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, stopID)
			return ok && j.State == "running" && p.ForegroundPGID == j.PGID
		})
		c.Check(s.Suspend(stopID) == nil, "suspend close-job")
		sp := jcAwait(c, s, "close-job stopped", 20*time.Second, func(p session.Snapshot) bool {
			j, ok := jcJob(p, stopID)
			return ok && jcAllMembers(j, "stopped", int(syscall.SIGSTOP))
		})
		sj, _ := jcJob(sp, stopID)
		var memberPIDs []int
		for _, m := range sj.Members {
			memberPIDs = append(memberPIDs, m.PID)
		}
		brokerPID := s.Snapshot().BrokerPID
		c.Check(len(memberPIDs) == 2, "close-job has two members")

		c.Check(s.Close() == nil, "Close first call")
		c.Check(s.Close() == nil, "Close is repeatable")
		c.Check(s.Snapshot().Closed, "Snapshot.Closed after Close")
		for _, pid := range memberPIDs {
			c.Check(syscall.Kill(pid, 0) == syscall.ESRCH, "stopped member pid=%d reaped after Close", pid)
		}
		c.Check(syscall.Kill(brokerPID, 0) == syscall.ESRCH, "broker pid=%d reaped after Close", brokerPID)
		_, err = s.StartJob([]string{"worker"}, false)
		c.Check(errors.Is(err, session.ErrClosed), "StartJob after Close -> ErrClosed: %v", err)
	})
}
