// Package session owns a workbench PTY and the broker control channel.
//
// Session is the production client of the broker's job-control protocol: it
// launches the fixed workbench binary in broker mode under one PTY, sends
// job-control commands over the private control pipe, correlates command
// replies and aggregates the broker's wait-result snapshots into Snapshot.
// The real state machine (process groups, terminal handoff, reaping) lives in
// internal/broker and is driven through the exported StartJob/Foreground/
// Background/Suspend methods used by the HTTP handler and the examples.
package session

import (
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"sync"
	"sync/atomic"
	"time"

	"example.com/workbench/internal/protocol"
	"github.com/creack/pty"
)

type Member = protocol.Member
type Job = protocol.Job

type Snapshot struct {
	BrokerPID      int    `json:"brokerPID"`
	ForegroundPGID int    `json:"foregroundPGID"`
	Jobs           []Job  `json:"jobs"`
	Output         string `json:"output"`
	LastError      string `json:"lastError"`
	Closed         bool   `json:"closed"`
}

// Sentinel errors let the HTTP layer choose status codes (400 vs 409/500).
var (
	ErrInvalidPlan = errors.New("session: invalid job plan")
	ErrNotFound    = errors.New("session: unknown job")
	ErrExited      = errors.New("session: job has exited")
	ErrClosed      = errors.New("session: closed")
)

// BrokerError carries a broker reply failure code.
type BrokerError struct {
	Code    string
	Message string
}

func (e *BrokerError) Error() string { return "session: broker: " + e.Message }
func (e *BrokerError) Unwrap() error {
	switch e.Code {
	case "invalid_plan":
		return ErrInvalidPlan
	case "not_found", "conflict":
		return ErrNotFound
	case "exited":
		return ErrExited
	case "closed":
		return ErrClosed
	default:
		return nil
	}
}

const replyTimeout = 15 * time.Second

type Session struct {
	mu        sync.Mutex
	controlMu sync.Mutex
	state     Snapshot
	control   *os.File
	terminal  *os.File
	process   *exec.Cmd
	done      chan struct{}
	once      sync.Once

	repliesMu sync.Mutex
	replies   map[string]chan protocol.Reply

	reqSeq atomic.Uint64
	jobSeq atomic.Uint64
}

// Open launches the workbench binary in broker mode with the fixed actor
// fixture and one shared PTY. The broker owns the session and controlling
// terminal; all jobs later share that terminal.
func Open(binary, fixture string) (*Session, error) {
	binary, err := filepath.Abs(binary)
	if err != nil {
		return nil, err
	}
	fixture, err = filepath.Abs(fixture)
	if err != nil {
		return nil, err
	}
	read, write, err := os.Pipe()
	if err != nil {
		return nil, err
	}
	events, eventWriter, err := os.Pipe()
	if err != nil {
		read.Close()
		write.Close()
		return nil, err
	}
	cmd := exec.Command(binary, "-broker", "-fixture", fixture)
	cmd.ExtraFiles = []*os.File{read, eventWriter}
	terminal, err := pty.StartWithSize(cmd, &pty.Winsize{Rows: 24, Cols: 80})
	read.Close()
	eventWriter.Close()
	if err != nil {
		write.Close()
		events.Close()
		return nil, err
	}
	s := &Session{
		control:  write,
		terminal: terminal,
		process:  cmd,
		done:     make(chan struct{}),
		replies:  make(map[string]chan protocol.Reply),
		state:    Snapshot{Jobs: []Job{}},
	}
	go s.readEvents(events)
	go s.readTerminal()
	go func() {
		_ = cmd.Wait()
		s.mu.Lock()
		s.state.Closed = true
		s.mu.Unlock()
		close(s.done)
	}()
	return s, nil
}

// readEvents decodes broker events. Replies are handed to the waiting call;
// state events are aggregated into the snapshot.
func (s *Session) readEvents(events *os.File) {
	defer events.Close()
	dec := json.NewDecoder(events)
	for {
		var e protocol.Event
		if err := dec.Decode(&e); err != nil {
			return
		}
		if e.Reply != nil {
			rep := *e.Reply
			s.repliesMu.Lock()
			ch := s.replies[rep.ReqID]
			s.repliesMu.Unlock()
			if ch != nil {
				select {
				case ch <- rep:
				default:
				}
			}
			continue
		}
		s.mu.Lock()
		if e.BrokerPID != 0 {
			s.state.BrokerPID = e.BrokerPID
		}
		if e.ForegroundPGID != 0 {
			s.state.ForegroundPGID = e.ForegroundPGID
		}
		if e.Error != "" {
			s.state.LastError = e.Error
		}
		if e.Job != nil {
			s.upsertJobLocked(*e.Job)
		}
		s.mu.Unlock()
	}
}

// upsertJobLocked replaces a job with the broker's fresh full snapshot or
// appends a newly seen job. Final (exited) snapshots are retained.
func (s *Session) upsertJobLocked(j Job) {
	for i := range s.state.Jobs {
		if s.state.Jobs[i].ID == j.ID {
			s.state.Jobs[i] = j
			return
		}
	}
	s.state.Jobs = append(s.state.Jobs, j)
}

func (s *Session) readTerminal() {
	buf := make([]byte, 4096)
	for {
		n, err := s.terminal.Read(buf)
		if n > 0 {
			s.mu.Lock()
			s.state.Output += string(buf[:n])
			if len(s.state.Output) > 65536 {
				s.state.Output = s.state.Output[len(s.state.Output)-65536:]
			}
			s.mu.Unlock()
		}
		if err != nil {
			return
		}
	}
}

func validateRoles(roles []string) error {
	if len(roles) < 1 || len(roles) > 2 {
		return fmt.Errorf("%w: need one or two roles, got %d", ErrInvalidPlan, len(roles))
	}
	for _, r := range roles {
		switch r {
		case "reader", "worker", "selfstop":
		default:
			return fmt.Errorf("%w: unknown role %q", ErrInvalidPlan, r)
		}
	}
	return nil
}

// call sends one command and waits for its correlated broker reply. The
// control mutex serializes writes and requests; state aggregation remains
// lock-free from the caller's perspective.
func (s *Session) call(cmd protocol.Command) (protocol.Reply, error) {
	if cmd.ReqID == "" {
		cmd.ReqID = fmt.Sprintf("req-%d", s.reqSeq.Add(1))
	}
	s.controlMu.Lock()
	defer s.controlMu.Unlock()

	s.mu.Lock()
	closed := s.state.Closed
	s.mu.Unlock()
	if closed {
		return protocol.Reply{}, ErrClosed
	}

	ch := make(chan protocol.Reply, 1)
	s.repliesMu.Lock()
	s.replies[cmd.ReqID] = ch
	s.repliesMu.Unlock()
	defer func() {
		s.repliesMu.Lock()
		delete(s.replies, cmd.ReqID)
		s.repliesMu.Unlock()
	}()

	if err := json.NewEncoder(s.control).Encode(cmd); err != nil {
		return protocol.Reply{}, err
	}
	select {
	case rep := <-ch:
		if !rep.OK {
			return rep, &BrokerError{Code: rep.Code, Message: rep.Error}
		}
		return rep, nil
	case <-time.After(replyTimeout):
		return protocol.Reply{}, errors.New("session: broker reply timeout")
	case <-s.done:
		return protocol.Reply{}, ErrClosed
	}
}

// Run remains the convenience entry point for the original foreground single
// reader page/API.
func (s *Session) Run() error {
	_, err := s.call(protocol.Command{Op: "run", Role: "reader"})
	return err
}

// StartJob creates a job of one or two ordered fixed actors. The returned ID
// is opaque and unique for the session. foreground hands the shared controlling
// terminal to the new group immediately after creation.
func (s *Session) StartJob(roles []string, foreground bool) (string, error) {
	if err := validateRoles(roles); err != nil {
		return "", err
	}
	id := fmt.Sprintf("job-%d", s.jobSeq.Add(1))
	rep, err := s.call(protocol.Command{
		Op:         "start",
		ID:         id,
		Roles:      append([]string(nil), roles...),
		Foreground: foreground,
	})
	if err != nil {
		return "", err
	}
	if rep.ID != "" {
		id = rep.ID
	}
	return id, nil
}

// Foreground hands the controlling terminal to the job's group and continues
// it before any state convergence is assumed.
func (s *Session) Foreground(id string) error {
	_, err := s.call(protocol.Command{Op: "foreground", ID: id})
	return err
}

// Background returns terminal ownership to the broker if needed and continues
// the job without giving it the terminal.
func (s *Session) Background(id string) error {
	_, err := s.call(protocol.Command{Op: "background", ID: id})
	return err
}

// Suspend sends SIGSTOP to the job's whole process group.
func (s *Session) Suspend(id string) error {
	_, err := s.call(protocol.Command{Op: "suspend", ID: id})
	return err
}

// Input writes raw bytes to the PTY master. Ctrl-C (0x03) and Ctrl-Z (0x1a)
// therefore traverse the terminal line discipline and reach the current
// foreground group; they are never delivered as direct PID signals.
func (s *Session) Input(text string) error {
	_, err := io.WriteString(s.terminal, text)
	return err
}

// Snapshot returns an independent deep copy of the aggregated state.
func (s *Session) Snapshot() Snapshot {
	s.mu.Lock()
	defer s.mu.Unlock()
	p := s.state
	p.Jobs = append([]Job(nil), p.Jobs...)
	for i := range p.Jobs {
		p.Jobs[i].Members = append([]Member(nil), p.Jobs[i].Members...)
	}
	return p
}

// Close is repeatable. It closes the control channel, which makes the broker
// continue/terminate/reap all owned groups and exit; Close waits for that and
// then closes the PTY master.
func (s *Session) Close() error {
	s.once.Do(func() {
		s.controlMu.Lock()
		_ = s.control.Close()
		s.controlMu.Unlock()
		<-s.done
		_ = s.terminal.Close()
		s.mu.Lock()
		s.state.Closed = true
		s.mu.Unlock()
	})
	return nil
}
