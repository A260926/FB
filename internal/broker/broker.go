// Package broker runs inside the session created by creack/pty.
// The current workbench runs one fixed interactive process, with no shell.
package broker

import (
	"encoding/json"
	"fmt"
	"os"
	"os/exec"
	"sync"
	"syscall"

	"example.com/workbench/internal/protocol"
)

func Serve(fixture string) error {
	control := os.NewFile(3, "control")
	events := os.NewFile(4, "events")
	defer control.Close()
	defer events.Close()
	var mu sync.Mutex
	enc := json.NewEncoder(events)
	emit := func(e protocol.Event) { mu.Lock(); defer mu.Unlock(); _ = enc.Encode(e) }
	fg, err := foreground()
	if err != nil {
		return err
	}
	emit(protocol.Event{BrokerPID: os.Getpid(), ForegroundPGID: fg})
	var child *exec.Cmd
	var done chan struct{}
	dec := json.NewDecoder(control)
	for {
		var request protocol.Command
		if err := dec.Decode(&request); err != nil {
			break
		}
		if request.Op != "run" || request.Role != "reader" {
			emit(protocol.Event{Error: "unsupported operation"})
			continue
		}
		if child != nil {
			emit(protocol.Event{Error: "this session has already run a job"})
			continue
		}
		cmd := exec.Command(fixture, "reader")
		cmd.Stdin = os.Stdin
		cmd.Stdout = os.Stdout
		cmd.Stderr = os.Stderr
		if err := cmd.Start(); err != nil {
			emit(protocol.Event{Error: err.Error()})
			continue
		}
		child = cmd
		done = make(chan struct{})
		pid := cmd.Process.Pid
		emit(protocol.Event{Job: &protocol.Job{ID: "single", PGID: syscall.Getpgrp(), State: "running", Members: []protocol.Member{{PID: pid, State: "running"}}}})
		go func() {
			err := cmd.Wait()
			code := 0
			sig := 0
			if err != nil {
				code = cmd.ProcessState.ExitCode()
				if ws, ok := cmd.ProcessState.Sys().(syscall.WaitStatus); ok && ws.Signaled() {
					sig = int(ws.Signal())
				}
			}
			emit(protocol.Event{Job: &protocol.Job{ID: "single", PGID: syscall.Getpgrp(), State: "exited", Members: []protocol.Member{{PID: pid, State: "exited", ExitCode: code, Signal: sig}}}})
			close(done)
		}()
	}
	if child != nil {
		select {
		case <-done:
		default:
			_ = child.Process.Kill()
			<-done
		}
	}
	return nil
}

func Main(fixture string) {
	if err := Serve(fixture); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
}
