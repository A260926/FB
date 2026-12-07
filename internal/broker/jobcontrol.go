// Job control for the single broker session.
//
// The broker is the direct parent of every actor member and the only process
// allowed to reap their wait results: one reaper drains wait4(2) with
// WNOHANG|WUNTRACED|WCONTINUED. Each job owns one process group whose PGID is
// its first member PID; every member of a job shares that group, and all jobs
// share the broker's one session and controlling PTY slave. Terminal
// ownership is always read back with TIOCGPGRP and changed with TIOCSPGRP;
// signals are delivered to whole groups with kill(-pgid, ...).
package broker

import (
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"os/exec"
	"os/signal"
	"sync"
	"syscall"
	"time"

	"example.com/workbench/internal/protocol"
)

const (
	memberRunning = "running"
	memberStopped = "stopped"
	memberExited  = "exited"
)

// Reply code wire values shared with the Session client.
const (
	codeInvalidPlan = "invalid_plan"
	codeNotFound    = "not_found"
	codeExited      = "exited"
	codeClosed      = "closed"
	codeLaunch      = "launch_failed"
	codeTerminal    = "terminal"
	codeConflict    = "conflict"
)

// allowedRoles is the fixed actor roster. No other program may be launched.
var allowedRoles = map[string]bool{
	"reader":   true,
	"worker":   true,
	"selfstop": true,
}

type member struct {
	pid     int
	role    string
	cmd     *exec.Cmd
	state   string
	stopSig int
	code    int
	sig     int
	reaped  bool
	job     *job
}

type job struct {
	id        string
	pgid      int
	roles     []string
	members   []*member
	published bool
	allReaped chan struct{}
	reapOnce  sync.Once
}

func (j *job) allReapedLocked() bool {
	if len(j.members) == 0 {
		return true
	}
	for _, m := range j.members {
		if !m.reaped {
			return false
		}
	}
	return true
}

// Manager owns the job table and the reaper goroutine. All mutable state is
// guarded by mu; the events encoder has its own mutex.
type Manager struct {
	fixture    string
	termFD     int
	brokerPGID int
	enc        *json.Encoder
	encMu      sync.Mutex

	mu       sync.Mutex
	jobs     map[string]*job
	byPID    map[int]*member
	pgidJob  map[int]*job
	shutdown bool
	seq      uint64

	stopReaper chan struct{}
	reaperDone chan struct{}
}

func NewManager(fixture string, events *os.File) *Manager {
	m := &Manager{
		fixture:    fixture,
		termFD:     int(os.Stdin.Fd()),
		brokerPGID: syscall.Getpgrp(),
		enc:        json.NewEncoder(events),
		jobs:       make(map[string]*job),
		byPID:      make(map[int]*member),
		pgidJob:    make(map[int]*job),
		stopReaper: make(chan struct{}),
		reaperDone: make(chan struct{}),
	}
	return m
}

// Start launches the single reaper and publishes the broker's real terminal
// ownership.
func (m *Manager) Start() {
	go m.runReaper()
	fg, err := terminalForeground(m.termFD)
	if err != nil {
		fg = m.brokerPGID
	}
	m.emitEvent(protocol.Event{BrokerPID: os.Getpid(), ForegroundPGID: fg})
}

func (m *Manager) emitEvent(e protocol.Event) {
	m.encMu.Lock()
	defer m.encMu.Unlock()
	_ = m.enc.Encode(e)
}

func reply(req protocol.Command, ok bool, code, id, msg string) protocol.Reply {
	return protocol.Reply{ReqID: req.ReqID, OK: ok, Code: code, ID: id, Error: msg}
}

func normalizeRoles(roles []string) ([]string, error) {
	if len(roles) < 1 || len(roles) > 2 {
		return nil, fmt.Errorf("a job needs one or two actor members, got %d", len(roles))
	}
	out := make([]string, len(roles))
	for i, r := range roles {
		if !allowedRoles[r] {
			return nil, fmt.Errorf("unsupported actor role %q", r)
		}
		out[i] = r
	}
	return out, nil
}

// Handle dispatches one decoded control command. It never waits for kernel
// state transitions: a successful reply acknowledges acceptance only.
func (m *Manager) Handle(req protocol.Command) protocol.Reply {
	switch req.Op {
	case "run":
		// Legacy single-reader entry point kept for the original page/API.
		req.Op = "start"
		if req.ID == "" {
			req.ID = "single"
		}
		if len(req.Roles) == 0 && req.Role != "" {
			req.Roles = []string{req.Role}
		}
		req.Foreground = true
		return m.StartJob(req)
	case "start":
		return m.StartJob(req)
	case "foreground", "background", "suspend":
		return m.Action(req)
	default:
		return reply(req, false, codeInvalidPlan, "", "unsupported operation: "+req.Op)
	}
}

// StartJob validates the plan, creates the ordered members in one shared
// group and optionally hands the controlling terminal to the new group before
// continuing it. Any spawn failure rolls back every started member.
func (m *Manager) StartJob(req protocol.Command) protocol.Reply {
	roles, err := normalizeRoles(req.Roles)
	if err != nil {
		return reply(req, false, codeInvalidPlan, "", err.Error())
	}
	id := req.ID
	if id == "" {
		m.mu.Lock()
		m.seq++
		id = fmt.Sprintf("job-%d", m.seq)
		m.mu.Unlock()
	}

	m.mu.Lock()
	if m.shutdown {
		m.mu.Unlock()
		return reply(req, false, codeClosed, id, "broker is closing")
	}
	if _, exists := m.jobs[id]; exists {
		m.mu.Unlock()
		return reply(req, false, codeConflict, id, "job id already exists: "+id)
	}
	j := &job{id: id, roles: roles, allReaped: make(chan struct{})}
	m.jobs[id] = j
	m.mu.Unlock()

	started, pgid, spawnErr := m.spawnMembers(roles, j)
	if spawnErr != nil {
		m.rollbackSpawn(j, started, pgid)
		m.mu.Lock()
		delete(m.jobs, id)
		if pgid > 0 {
			delete(m.pgidJob, pgid)
		}
		for _, mm := range started {
			delete(m.byPID, mm.pid)
		}
		m.mu.Unlock()
		m.emitEvent(protocol.Event{Error: "job start failed: " + spawnErr.Error()})
		return reply(req, false, codeLaunch, id, spawnErr.Error())
	}

	m.mu.Lock()
	j.pgid = pgid
	j.published = true
	m.pgidJob[pgid] = j
	for _, mm := range started {
		m.byPID[mm.pid] = mm
	}
	m.mu.Unlock()

	if req.Foreground {
		// Hand the terminal over first; only then continue the group so a
		// reader that raced into an early SIGTTIN stop is recovered.
		if err := terminalSetForeground(m.termFD, pgid); err != nil {
			m.teardownJob(id)
			_ = terminalSetForeground(m.termFD, m.brokerPGID)
			return reply(req, false, codeTerminal, id, "TIOCSPGRP failed: "+err.Error())
		}
		if err := syscall.Kill(-pgid, syscall.SIGCONT); err != nil && !errors.Is(err, syscall.ESRCH) {
			m.emitEvent(protocol.Event{Error: "SIGCONT group failed: " + err.Error()})
		}
	}

	m.broadcast(id)
	return reply(req, true, "", id, "")
}

// spawnMembers starts the ordered members. The first member becomes the
// group leader (Setpgid with pgid 0 makes its PID the PGID); every later
// member joins that exact group.
func (m *Manager) spawnMembers(roles []string, j *job) ([]*member, int, error) {
	started := make([]*member, 0, len(roles))
	pgid := 0
	for i, role := range roles {
		cmd := exec.Command(m.fixture, role)
		// Terminal bytes stay on the broker's controlling slave; no new PTY
		// and no shell.
		cmd.Stdin = os.Stdin
		cmd.Stdout = os.Stdout
		cmd.Stderr = os.Stderr
		attr := &syscall.SysProcAttr{Setpgid: true}
		if i > 0 {
			attr.Pgid = pgid
		}
		cmd.SysProcAttr = attr
		if err := cmd.Start(); err != nil {
			return started, pgid, fmt.Errorf("member %d role %q: %w", i+1, role, err)
		}
		mm := &member{pid: cmd.Process.Pid, role: role, cmd: cmd, state: memberRunning, job: j}
		if i == 0 {
			pgid = mm.pid
		}
		m.mu.Lock()
		j.members = append(j.members, mm)
		m.byPID[mm.pid] = mm
		m.mu.Unlock()
		started = append(started, mm)
	}
	return started, pgid, nil
}

// rollbackSpawn terminates a partially created job and waits for the single
// reaper to collect every started member.
func (m *Manager) rollbackSpawn(j *job, started []*member, pgid int) {
	if len(started) == 0 {
		return
	}
	if pgid > 0 {
		_ = syscall.Kill(-pgid, syscall.SIGKILL)
	}
	for _, mm := range started {
		_ = syscall.Kill(mm.pid, syscall.SIGKILL)
	}
	select {
	case <-j.allReaped:
	case <-time.After(2 * time.Second):
	}
}

// Action performs one job-control request against live, owned state only.
func (m *Manager) Action(req protocol.Command) protocol.Reply {
	m.mu.Lock()
	if m.shutdown {
		m.mu.Unlock()
		return reply(req, false, codeClosed, req.ID, "broker is closing")
	}
	j := m.jobs[req.ID]
	if j == nil {
		m.mu.Unlock()
		return reply(req, false, codeNotFound, req.ID, "unknown job: "+req.ID)
	}
	if j.allReapedLocked() {
		m.mu.Unlock()
		// Never signal a numeric group after all owned members are reaped;
		// the PGID number may already be reusable by an unrelated group.
		return reply(req, false, codeExited, req.ID, "job has exited: "+req.ID)
	}
	pgid := j.pgid
	m.mu.Unlock()

	switch req.Op {
	case "foreground":
		fg, err := terminalForeground(m.termFD)
		if err != nil {
			fg = 0
		}
		if fg != pgid {
			if err := terminalSetForeground(m.termFD, pgid); err != nil {
				return reply(req, false, codeTerminal, req.ID, "TIOCSPGRP failed: "+err.Error())
			}
		}
		// Terminal ownership is established before the continue.
		if err := syscall.Kill(-pgid, syscall.SIGCONT); err != nil && !errors.Is(err, syscall.ESRCH) {
			return reply(req, false, codeTerminal, req.ID, "SIGCONT failed: "+err.Error())
		}
	case "background":
		fg, err := terminalForeground(m.termFD)
		if err != nil {
			fg = 0
		}
		// Return the terminal to the broker only when this group owns it;
		// never touch another group's foreground ownership.
		if fg == pgid {
			if err := terminalSetForeground(m.termFD, m.brokerPGID); err != nil {
				return reply(req, false, codeTerminal, req.ID, "TIOCSPGRP failed: "+err.Error())
			}
		}
		if err := syscall.Kill(-pgid, syscall.SIGCONT); err != nil && !errors.Is(err, syscall.ESRCH) {
			return reply(req, false, codeTerminal, req.ID, "SIGCONT failed: "+err.Error())
		}
	case "suspend":
		if err := syscall.Kill(-pgid, syscall.SIGSTOP); err != nil && !errors.Is(err, syscall.ESRCH) {
			return reply(req, false, codeTerminal, req.ID, "SIGSTOP failed: "+err.Error())
		}
	}

	m.broadcast(req.ID)
	return reply(req, true, "", req.ID, "")
}

// teardownJob kills and reaps a job after a terminal-handoff failure.
func (m *Manager) teardownJob(id string) {
	m.mu.Lock()
	j := m.jobs[id]
	var pgid int
	if j != nil {
		pgid = j.pgid
	}
	m.mu.Unlock()
	if j == nil {
		return
	}
	if pgid > 0 {
		_ = syscall.Kill(-pgid, syscall.SIGKILL)
	}
	select {
	case <-j.allReaped:
	case <-time.After(2 * time.Second):
	}
	m.mu.Lock()
	delete(m.jobs, id)
	delete(m.pgidJob, pgid)
	for _, mm := range j.members {
		delete(m.byPID, mm.pid)
	}
	m.mu.Unlock()
}

// snapshotLocked builds an independent protocol value. The caller holds mu.
func (m *Manager) snapshotLocked(j *job) protocol.Job {
	pj := protocol.Job{ID: j.id, PGID: j.pgid, State: aggregateState(j), Members: make([]protocol.Member, 0, len(j.members))}
	for _, mm := range j.members {
		pj.Members = append(pj.Members, protocol.Member{
			PID:            mm.pid,
			Role:           mm.role,
			State:          mm.state,
			StopSignal:     mm.stopSig,
			StopSignalName: signalName(mm.stopSig),
			ExitCode:       mm.code,
			Signal:         mm.sig,
			SignalName:     signalName(mm.sig),
		})
	}
	return pj
}

func aggregateState(j *job) string {
	reaped, stopped, live := 0, 0, 0
	for _, mm := range j.members {
		switch mm.state {
		case memberExited:
			reaped++
		case memberStopped:
			stopped++
			live++
		default:
			live++
		}
	}
	if reaped == len(j.members) {
		return "exited"
	}
	if live == stopped {
		return "stopped"
	}
	return "running"
}

// broadcast emits one fresh full job snapshot plus the real current fg pgrp.
func (m *Manager) broadcast(id string) {
	m.mu.Lock()
	j := m.jobs[id]
	if j == nil {
		m.mu.Unlock()
		return
	}
	snap := m.snapshotLocked(j)
	fg, err := terminalForeground(m.termFD)
	if err != nil {
		fg = m.brokerPGID
	}
	m.mu.Unlock()
	m.emitEvent(protocol.Event{Job: &snap, ForegroundPGID: fg})
}

// runReaper is the single owner of child wait results. SIGCHLD is only a
// wakeup hint and may coalesce, so every wake drains all available statuses.
func (m *Manager) runReaper() {
	defer close(m.reaperDone)
	ch := make(chan os.Signal, 32)
	signal.Notify(ch, syscall.SIGCHLD)
	defer signal.Stop(ch)
	ticker := time.NewTicker(50 * time.Millisecond)
	defer ticker.Stop()
	for {
		affected := m.drain()
		if len(affected) > 0 {
			m.publish(affected)
		}
		select {
		case <-m.stopReaper:
			affected = m.drain()
			if len(affected) > 0 {
				m.publish(affected)
			}
			return
		case <-ch:
		case <-ticker.C:
		}
	}
}

// drain reaps every currently available child status and applies it to the
// owned member records. It returns the jobs whose state may have changed.
func (m *Manager) drain() map[*job]struct{} {
	affected := make(map[*job]struct{})
	for {
		var ws syscall.WaitStatus
		pid, err := syscall.Wait4(-1, &ws, syscall.WNOHANG|syscall.WUNTRACED|syscall.WCONTINUED, nil)
		if err != nil || pid <= 0 {
			return affected
		}
		m.mu.Lock()
		mm := m.byPID[pid]
		var j *job
		if mm != nil {
			j = mm.job
			kind, stopSig, exitCode, exitSig := classifyWait(uint32(ws))
			switch kind {
			case waitExited:
				mm.state = memberExited
				mm.code = exitCode
				mm.sig = exitSig
				mm.stopSig = 0
				mm.reaped = true
			case waitStopped:
				mm.state = memberStopped
				mm.stopSig = stopSig
			case waitContinued:
				mm.state = memberRunning
				mm.stopSig = 0
			}
			if j.allReapedLocked() {
				j.reapOnce.Do(func() { close(j.allReaped) })
			}
			affected[j] = struct{}{}
		}
		m.mu.Unlock()
	}
}

// Wait-status classes returned by classifyWait.
const (
	waitExited    = "exited"
	waitStopped   = "stopped"
	waitContinued = "continued"
)

// classifyWait decodes the raw wait4 status word using the stable kernel
// layout. Decoding directly is deliberate: the Go syscall.WaitStatus
// accessors vary by toolchain (on Darwin/Go 1.27 a genuine SIGSTOP stop word
// 0x117f is reported as Continued), while the contract requires the real
// WUNTRACED/WCONTINUED result and the numeric stop cause.
//
// Layout (darwin and linux share the low-byte encoding for these events):
//   - low byte 0x00: normal exit, exit code in bits 8..15
//   - low byte 0x7f: stopped, stop signal in bits 8..14
//   - low byte otherwise: death by signal (low byte is the signal number)
//
// Continuation is reported as 0xffff on Linux and as a stop-marker word with
// SIGCONT in the signal field on Darwin (observed 0x137f).
func classifyWait(w uint32) (kind string, stopSig int, exitCode int, exitSig int) {
	low := w & 0x7f
	switch {
	case low == 0x00:
		return waitExited, 0, int((w >> 8) & 0xff), 0
	case low == 0x7f:
		sig := int((w >> 8) & 0x7f)
		if w == 0xffff || sig == int(syscall.SIGCONT) {
			return waitContinued, 0, 0, 0
		}
		return waitStopped, sig, 0, 0
	default:
		return waitExited, 0, -1, int(low)
	}
}

// publish settles terminal ownership after kernel state changes and emits
// snapshots for every affected published job. Once all live members of the
// current foreground group are stopped or exited, the terminal is reclaimed
// for the broker before the settled snapshot is published.
func (m *Manager) publish(affected map[*job]struct{}) {
	m.mu.Lock()
	fg, err := terminalForeground(m.termFD)
	if err != nil {
		fg = m.brokerPGID
	}
	if owner := m.pgidJob[fg]; owner != nil && fg != m.brokerPGID && allLiveSettled(owner) {
		if setErr := terminalSetForeground(m.termFD, m.brokerPGID); setErr == nil {
			if fg2, qerr := terminalForeground(m.termFD); qerr == nil {
				fg = fg2
			} else {
				fg = m.brokerPGID
			}
		}
	}
	events := make([]protocol.Event, 0, len(affected))
	for j := range affected {
		if !j.published {
			continue
		}
		snap := m.snapshotLocked(j)
		events = append(events, protocol.Event{Job: &snap, ForegroundPGID: fg})
	}
	m.mu.Unlock()
	for i := range events {
		m.emitEvent(events[i])
	}
}

func allLiveSettled(j *job) bool {
	for _, mm := range j.members {
		if mm.state == memberRunning {
			return false
		}
	}
	return true
}

// Shutdown seals the manager and reaps every owned member. Stopped groups are
// continued first so termination reaches them; escalation to SIGKILL is
// bounded, and the call returns only after all children are collected.
func (m *Manager) Shutdown() {
	m.mu.Lock()
	if m.shutdown {
		m.mu.Unlock()
		return
	}
	m.shutdown = true
	jobs := make([]*job, 0, len(m.jobs))
	for _, j := range m.jobs {
		jobs = append(jobs, j)
	}
	m.mu.Unlock()

	for _, j := range jobs {
		if j.pgid > 0 {
			_ = syscall.Kill(-j.pgid, syscall.SIGCONT)
		}
	}
	for _, j := range jobs {
		m.mu.Lock()
		alive := !j.allReapedLocked()
		m.mu.Unlock()
		if alive && j.pgid > 0 {
			_ = syscall.Kill(-j.pgid, syscall.SIGTERM)
		}
	}

	start := time.Now()
	escalated := false
	deadline := start.Add(2500 * time.Millisecond)
	for time.Now().Before(deadline) {
		allDone := true
		m.mu.Lock()
		for _, j := range jobs {
			if !j.allReapedLocked() {
				allDone = false
			}
		}
		m.mu.Unlock()
		if allDone {
			break
		}
		if !escalated && time.Since(start) > 1200*time.Millisecond {
			for _, j := range jobs {
				if j.pgid > 0 {
					_ = syscall.Kill(-j.pgid, syscall.SIGKILL)
				}
			}
			escalated = true
		}
		time.Sleep(20 * time.Millisecond)
	}
	for _, j := range jobs {
		m.mu.Lock()
		still := !j.allReapedLocked()
		m.mu.Unlock()
		if still && j.pgid > 0 {
			_ = syscall.Kill(-j.pgid, syscall.SIGKILL)
		}
	}
	// Give the single reaper a final bounded window to collect the backstop
	// SIGKILLed members before stopping its loop.
	finalDeadline := time.Now().Add(500 * time.Millisecond)
	for time.Now().Before(finalDeadline) {
		allDone := true
		m.mu.Lock()
		for _, j := range jobs {
			if !j.allReapedLocked() {
				allDone = false
			}
		}
		m.mu.Unlock()
		if allDone {
			break
		}
		time.Sleep(10 * time.Millisecond)
	}

	close(m.stopReaper)
	<-m.reaperDone
}

func signalName(sig int) string {
	switch syscall.Signal(sig) {
	case syscall.SIGHUP:
		return "SIGHUP"
	case syscall.SIGINT:
		return "SIGINT"
	case syscall.SIGQUIT:
		return "SIGQUIT"
	case syscall.SIGILL:
		return "SIGILL"
	case syscall.SIGTRAP:
		return "SIGTRAP"
	case syscall.SIGABRT:
		return "SIGABRT"
	case syscall.SIGKILL:
		return "SIGKILL"
	case syscall.SIGTERM:
		return "SIGTERM"
	case syscall.SIGCONT:
		return "SIGCONT"
	case syscall.SIGSTOP:
		return "SIGSTOP"
	case syscall.SIGTSTP:
		return "SIGTSTP"
	case syscall.SIGTTIN:
		return "SIGTTIN"
	case syscall.SIGTTOU:
		return "SIGTTOU"
	case syscall.SIGCHLD:
		return "SIGCHLD"
	default:
		return fmt.Sprintf("SIG%d", sig)
	}
}
