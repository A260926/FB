package outbox

import (
	"context"
	"errors"
	"fmt"
	"io"
	"net"
	"strings"
	"sync"
	"time"

	smtp "github.com/emersion/go-smtp"
)

// Per-recipient delivery states. The durable snapshot is the authority: a
// failed Save may leave either the previous snapshot or the candidate on disk,
// so every transition that matters is written before the next SMTP step.
const (
	StatePending   = "pending"
	StateRetryable = "retryable"
	StateRejected  = "rejected"
	StateDelivered = "delivered"
	StateInFlight  = "in_flight"
	StateUnknown   = "unknown"
)

// Aggregate job labels. "sent" is kept for the all-delivered case.
const (
	jobQueued   = "queued"
	jobInFlight = "in_flight"
	jobUnknown  = "unknown"
	jobRejected = "rejected"
	jobPartial  = "partial"
	jobSent     = "sent"
)

// ErrNotFound is returned when the job does not exist.
var ErrNotFound = errors.New("job not found")

// ErrConflict marks a concurrent mutation of the same job and a resolve that
// carries a stale revision. Both map to HTTP 409.
var ErrConflict = errors.New("job is busy")

// ErrStaleRevision marks a resolve whose revision is not current.
var ErrStaleRevision = errors.New("stale revision")

// ErrInvalidRequest wraps validation failures which map to HTTP 400.
var ErrInvalidRequest = errors.New("invalid request")

func invalidf(format string, args ...interface{}) error {
	return fmt.Errorf("%w: %s", ErrInvalidRequest, fmt.Sprintf(format, args...))
}

type Recipient struct {
	Address string `json:"address"`
	State   string `json:"state"`
}

type Job struct {
	ID         string      `json:"id"`
	From       string      `json:"from"`
	To         []string    `json:"to"`
	Message    string      `json:"message"`
	State      string      `json:"state"`
	Revision   uint64      `json:"revision"`
	Attempts   int         `json:"attempts"`
	LastError  string      `json:"last_error,omitempty"`
	Recipients []Recipient `json:"recipients"`
}

type Service struct {
	mu    sync.Mutex
	locks map[string]*sync.Mutex
	store Store
	relay string
}

func New(store Store, relay string) (*Service, error) {
	jobs, err := store.List()
	if err != nil {
		return nil, err
	}
	// Recover durable in_flight checkpoints conservatively before serving any
	// HTTP work. This includes crashes that happened between the checkpoint and
	// actually sending DATA. Fully persisted delivered snapshots are preserved.
	for _, j := range jobs {
		if !recoverInFlight(&j) {
			continue
		}
		if err := store.Save(j); err != nil {
			return nil, err
		}
	}
	return &Service{store: store, relay: relay, locks: map[string]*sync.Mutex{}}, nil
}

func recoverInFlight(j *Job) bool {
	changed := false
	for i := range j.Recipients {
		if j.Recipients[i].State == StateInFlight {
			j.Recipients[i].State = StateUnknown
			changed = true
		}
	}
	if changed {
		j.Revision++
		j.State = aggregate(j.Recipients)
	}
	return changed
}

func aggregate(rs []Recipient) string {
	if len(rs) == 0 {
		return jobQueued
	}
	allDelivered, allRejected, allPending := true, true, true
	anyInFlight, anyUnknown := false, false
	for _, r := range rs {
		if r.State != StateDelivered {
			allDelivered = false
		}
		if r.State != StateRejected {
			allRejected = false
		}
		if r.State != StatePending {
			allPending = false
		}
		if r.State == StateInFlight {
			anyInFlight = true
		}
		if r.State == StateUnknown {
			anyUnknown = true
		}
	}
	switch {
	case allDelivered:
		return jobSent
	case anyInFlight:
		return jobInFlight
	case anyUnknown:
		return jobUnknown
	case allRejected:
		return jobRejected
	case allPending:
		return jobQueued
	default:
		return jobPartial
	}
}

func (s *Service) lockJob(id string) (*sync.Mutex, bool) {
	s.mu.Lock()
	l := s.locks[id]
	if l == nil {
		l = &sync.Mutex{}
		s.locks[id] = l
	}
	s.mu.Unlock()
	return l, l.TryLock()
}

func (s *Service) Create(j Job) (Job, error) {
	// Validate before taking the job lock so malformed requests never contend
	// with a mutating attempt/resolve.
	if !validID.MatchString(j.ID) || j.From == "" || len(j.To) == 0 || !strings.Contains(j.Message, "\r\n\r\n") {
		return Job{}, invalidf("invalid message")
	}
	addresses := append([]string{j.From}, j.To...)
	seen := map[string]bool{}
	for i, a := range addresses {
		if strings.ContainsAny(a, "\r\n<>") || !strings.Contains(a, "@") {
			return Job{}, invalidf("invalid envelope")
		}
		if i > 0 {
			if seen[a] {
				return Job{}, invalidf("duplicate recipient")
			}
			seen[a] = true
		}
	}

	l, ok := s.lockJob(j.ID)
	if !ok {
		return Job{}, ErrConflict
	}
	defer l.Unlock()

	if _, err := s.store.Load(j.ID); err == nil {
		return Job{}, invalidf("duplicate job")
	} else if !errors.Is(err, ErrNotFound) {
		return Job{}, err
	}
	j.To = append([]string(nil), j.To...)
	j.Recipients = make([]Recipient, len(j.To))
	for i, a := range j.To {
		j.Recipients[i] = Recipient{Address: a, State: StatePending}
	}
	j.State = jobQueued
	j.Revision = 1
	j.Attempts = 0
	j.LastError = ""
	return j, s.store.Save(j)
}

func (s *Service) Get(id string) (Job, error) {
	return s.store.Load(id)
}

// Attempt submits only the pending/retryable recipients of one immutable
// message. It returns the persisted snapshot along with a nil error for SMTP
// business outcomes; only store/infrastructure failures are errors.
func (s *Service) Attempt(ctx context.Context, id string) (Job, error) {
	l, ok := s.lockJob(id)
	if !ok {
		return Job{}, ErrConflict
	}
	defer l.Unlock()

	j, err := s.store.Load(id)
	if err != nil {
		return Job{}, err
	}

	var eligible []int
	for i, r := range j.Recipients {
		if r.State == StatePending || r.State == StateRetryable {
			eligible = append(eligible, i)
		}
	}
	if len(eligible) == 0 {
		// No work to do: return the current snapshot and never dial.
		return j, nil
	}

	j.Attempts++
	j.Revision++
	j.LastError = ""

	conn, err := (&net.Dialer{Timeout: 3 * time.Second}).DialContext(ctx, "tcp", s.relay)
	if err != nil {
		// Network failure before any message content: eligible addresses stay
		// retryable.
		for _, i := range eligible {
			j.Recipients[i].State = StateRetryable
		}
		j.LastError = err.Error()
		return s.finish(j)
	}
	c := smtp.NewClient(conn)
	c.CommandTimeout = 5 * time.Second
	c.SubmissionTimeout = 10 * time.Second
	defer c.Close()

	// MAIL FROM. An explicit 4xx is retryable, 5xx permanent; a network
	// failure leaves the whole eligible set retryable.
	if err := c.Mail(j.From, nil); err != nil {
		state := StateRetryable
		if code, explicit := smtpCode(err); explicit {
			state = stateForCode(code)
		}
		for _, i := range eligible {
			j.Recipients[i].State = state
		}
		j.LastError = err.Error()
		return s.finish(j)
	}

	var accepted []int
	for pos, idx := range eligible {
		addr := j.Recipients[idx].Address
		err := c.Rcpt(addr, nil)
		if err == nil {
			accepted = append(accepted, idx)
			continue
		}
		if code, explicit := smtpCode(err); explicit {
			// 4xx retryable, 5xx permanently rejected; the remaining
			// recipients still get their own RCPT command.
			j.Recipients[idx].State = stateForCode(code)
			j.LastError = err.Error()
			continue
		}
		// Network/protocol failure before DATA. No content has been sent:
		// accepted addresses and all not-yet-checked eligible addresses are
		// retryable. Earlier explicit refusals remain rejected.
		for _, k := range accepted {
			j.Recipients[k].State = StateRetryable
		}
		for _, k := range eligible[pos:] {
			if j.Recipients[k].State != StateRejected {
				j.Recipients[k].State = StateRetryable
			}
		}
		j.LastError = err.Error()
		return s.finish(j)
	}

	if len(accepted) == 0 {
		// No successful RCPT: DATA must not be sent.
		return s.finish(j)
	}

	// The critical window: durably record the accepted set as in_flight before
	// DATA. If this checkpoint cannot be written, DATA is never sent.
	for _, i := range accepted {
		j.Recipients[i].State = StateInFlight
	}
	j.State = aggregate(j.Recipients)
	if err := s.store.Save(j); err != nil {
		return Job{}, err
	}
	inFlight := make([]int, len(accepted))
	copy(inFlight, accepted)

	cmd, err := c.Data()
	if err != nil {
		state := StateRetryable // no 354 yet: content never entered
		if code, explicit := smtpCode(err); explicit {
			state = stateForCode(code)
		}
		for _, i := range inFlight {
			j.Recipients[i].State = state
		}
		j.LastError = err.Error()
		return s.finish(j)
	}

	if _, err := io.Copy(cmd, strings.NewReader(j.Message)); err != nil {
		// Content phase: the server may or may not have consumed it.
		return s.markUnknown(j, inFlight, err)
	}

	if _, err := cmd.CloseWithResponse(); err != nil {
		if code, explicit := smtpCode(err); explicit {
			for _, i := range inFlight {
				j.Recipients[i].State = stateForCode(code)
			}
			j.LastError = err.Error()
			return s.finish(j)
		}
		// Lost or malformed final reply: delivery is uncertain.
		return s.markUnknown(j, inFlight, err)
	}

	for _, i := range inFlight {
		j.Recipients[i].State = StateDelivered
	}
	j.LastError = ""
	return s.finish(j)
}

func (s *Service) markUnknown(j Job, set []int, cause error) (Job, error) {
	for _, i := range set {
		j.Recipients[i].State = StateUnknown
	}
	j.LastError = cause.Error()
	return s.finish(j)
}

func (s *Service) finish(j Job) (Job, error) {
	j.State = aggregate(j.Recipients)
	if err := s.store.Save(j); err != nil {
		return Job{}, err
	}
	return j, nil
}

func smtpCode(err error) (int, bool) {
	var se *smtp.SMTPError
	if errors.As(err, &se) {
		return se.Code, true
	}
	return 0, false
}

func stateForCode(code int) string {
	if code/100 == 5 {
		return StateRejected
	}
	return StateRetryable
}

type Decision struct {
	Address string `json:"address"`
	Action  string `json:"action"`
}

type ResolveRequest struct {
	Revision  uint64     `json:"revision"`
	Decisions []Decision `json:"decisions"`
}

// Resolve applies an operator decision to unknown recipients atomically.
func (s *Service) Resolve(id string, req ResolveRequest) (Job, error) {
	l, ok := s.lockJob(id)
	if !ok {
		return Job{}, ErrConflict
	}
	defer l.Unlock()

	j, err := s.store.Load(id)
	if err != nil {
		return Job{}, err
	}
	if req.Revision != j.Revision {
		return j, ErrStaleRevision
	}
	if len(req.Decisions) == 0 {
		return j, invalidf("decisions required")
	}

	byAddress := make(map[string]int, len(j.Recipients))
	for i, r := range j.Recipients {
		byAddress[r.Address] = i
	}
	target := map[string]string{
		"accept":  StateDelivered,
		"retry":   StateRetryable,
		"abandon": StateRejected,
	}
	seen := make(map[string]bool, len(req.Decisions))
	for _, d := range req.Decisions {
		i, ok := byAddress[d.Address]
		if !ok {
			return j, invalidf("unknown address %q", d.Address)
		}
		if seen[d.Address] {
			return j, invalidf("duplicate decision for %q", d.Address)
		}
		seen[d.Address] = true
		to, ok := target[d.Action]
		if !ok {
			return j, invalidf("invalid action %q", d.Action)
		}
		if j.Recipients[i].State != StateUnknown {
			return j, invalidf("recipient %q is not unknown", d.Address)
		}
		_ = to
	}
	// The whole list validated: apply every decision in one snapshot write.
	for _, d := range req.Decisions {
		j.Recipients[byAddress[d.Address]].State = target[d.Action]
	}
	j.Revision++
	j.LastError = ""
	j.State = aggregate(j.Recipients)
	if err := s.store.Save(j); err != nil {
		return Job{}, err
	}
	return j, nil
}
