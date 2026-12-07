// Package session owns a workbench PTY and the separate broker control channel.
package session

import (
	"encoding/json"
	"errors"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"sync"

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
type Session struct {
	mu        sync.Mutex
	controlMu sync.Mutex
	state     Snapshot
	control   *os.File
	terminal  *os.File
	process   *exec.Cmd
	done      chan struct{}
	once      sync.Once
}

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
	s := &Session{control: write, terminal: terminal, process: cmd, done: make(chan struct{})}
	go func() {
		defer events.Close()
		dec := json.NewDecoder(events)
		for {
			var e protocol.Event
			if dec.Decode(&e) != nil {
				return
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
				s.state.Jobs = []Job{*e.Job}
			}
			s.mu.Unlock()
		}
	}()
	go func() {
		buf := make([]byte, 4096)
		for {
			n, err := terminal.Read(buf)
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
	}()
	go func() { _ = cmd.Wait(); s.mu.Lock(); s.state.Closed = true; s.mu.Unlock(); close(s.done) }()
	return s, nil
}
func (s *Session) Run() error {
	s.controlMu.Lock()
	defer s.controlMu.Unlock()
	s.mu.Lock()
	closed := s.state.Closed
	s.mu.Unlock()
	if closed {
		return errors.New("closed")
	}
	return json.NewEncoder(s.control).Encode(protocol.Command{Op: "run", Role: "reader"})
}
func (s *Session) Input(text string) error { _, err := io.WriteString(s.terminal, text); return err }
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
func (s *Session) Close() error {
	s.once.Do(func() {
		s.controlMu.Lock()
		_ = s.control.Close()
		s.controlMu.Unlock()
		<-s.done
		_ = s.terminal.Close()
	})
	return nil
}
