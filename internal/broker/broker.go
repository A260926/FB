// Package broker runs inside the session created by creack/pty.
// The workbench is not a shell: it only launches the fixed actor program,
// organized into one- or two-member jobs sharing a process group and the
// broker's single controlling terminal.
package broker

import (
	"encoding/json"
	"fmt"
	"os"

	"example.com/workbench/internal/protocol"
)

// Serve reads JSON commands from the private control pipe (fd 3), drives the
// job-control Manager, and writes status/reply events to the private events
// pipe (fd 4). It returns after the control pipe closes and all owned children
// have been terminated and reaped.
func Serve(fixture string) error {
	control := os.NewFile(3, "control")
	events := os.NewFile(4, "events")
	defer control.Close()
	defer events.Close()

	mgr := NewManager(fixture, events)
	mgr.Start()

	dec := json.NewDecoder(control)
	for {
		var request protocol.Command
		if err := dec.Decode(&request); err != nil {
			break
		}
		reply := mgr.Handle(request)
		mgr.emitEvent(protocol.Event{Reply: &reply})
	}

	// Control channel closed (Session.Close): seal admissions and clean up
	// every owned process group, continuing stopped groups first.
	mgr.Shutdown()
	return nil
}

func Main(fixture string) {
	if err := Serve(fixture); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
}
