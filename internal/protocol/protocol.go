// Package protocol carries application control separately from terminal bytes.
package protocol

type Command struct {
	Op   string `json:"op"`
	Role string `json:"role,omitempty"`
}
type Member struct {
	PID        int    `json:"pid"`
	State      string `json:"state"`
	StopSignal int    `json:"stopSignal"`
	ExitCode   int    `json:"exitCode"`
	Signal     int    `json:"signal"`
}
type Job struct {
	ID      string   `json:"id"`
	PGID    int      `json:"pgid"`
	State   string   `json:"state"`
	Members []Member `json:"members"`
}
type Event struct {
	BrokerPID      int    `json:"brokerPID,omitempty"`
	ForegroundPGID int    `json:"foregroundPGID,omitempty"`
	Job            *Job   `json:"job,omitempty"`
	Error          string `json:"error,omitempty"`
}
