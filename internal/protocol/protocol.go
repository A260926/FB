// Package protocol carries application control separately from terminal bytes.
package protocol

// Command is one JSON request sent from the Session client to the broker over
// the private control pipe. Op is one of "run" (legacy single reader),
// "start", "foreground", "background" or "suspend". ReqID correlates the
// optional Reply event with the request.
type Command struct {
	Op         string   `json:"op"`
	ReqID      string   `json:"reqID,omitempty"`
	Role       string   `json:"role,omitempty"`
	Roles      []string `json:"roles,omitempty"`
	Foreground bool     `json:"foreground,omitempty"`
	ID         string   `json:"id,omitempty"`
}

type Member struct {
	PID            int    `json:"pid"`
	Role           string `json:"role,omitempty"`
	State          string `json:"state"`
	StopSignal     int    `json:"stopSignal"`
	StopSignalName string `json:"stopSignalName,omitempty"`
	ExitCode       int    `json:"exitCode"`
	Signal         int    `json:"signal"`
	SignalName     string `json:"signalName,omitempty"`
}
type Job struct {
	ID      string   `json:"id"`
	PGID    int      `json:"pgid"`
	State   string   `json:"state"`
	Members []Member `json:"members"`
}

// Reply acknowledges a command. OK reports that the broker accepted and acted
// on the request; it is not a kernel stop/continue/exit notification. Code is
// a stable machine-readable failure class: invalid_plan, not_found, exited,
// closed, launch_failed or terminal.
type Reply struct {
	ReqID string `json:"reqID"`
	OK    bool   `json:"ok"`
	ID    string `json:"id,omitempty"`
	Code  string `json:"code,omitempty"`
	Error string `json:"error,omitempty"`
}

type Event struct {
	BrokerPID      int    `json:"brokerPID,omitempty"`
	ForegroundPGID int    `json:"foregroundPGID,omitempty"`
	Job            *Job   `json:"job,omitempty"`
	Error          string `json:"error,omitempty"`
	Reply          *Reply `json:"reply,omitempty"`
}
