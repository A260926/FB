package client

import (
	"context"
	"database/sql"
	"errors"
	"fmt"
	"log"
	"regexp"
	"strings"
	"sync"
	"time"

	"github.com/jmoiron/sqlx"
	"github.com/lib/pq"
	"github.com/tuvistavie/securerandom"

	"github.com/sosedoff/pgweb/pkg/command"
)

// Timeline statuses.
const (
	// TimelineActive means the transaction is open and accepts steps.
	TimelineActive = "active"
	// TimelineTerminating means the timeline is being torn down.
	TimelineTerminating = "terminating"
	// TimelineCommitted means the transaction was committed.
	TimelineCommitted = "committed"
	// TimelineRolledBack means the transaction was rolled back in full.
	TimelineRolledBack = "rolled_back"
	// TimelineTerminated means the timeline is dead (connection lost or
	// cleaned up) and can no longer be committed.
	TimelineTerminated = "terminated"
)

// Timeline step statuses.
const (
	// StepOK marks a node whose changes are part of the current prefix.
	StepOK = "ok"
	// StepError marks a step that failed and was undone.
	StepError = "error"
	// StepCanceled marks a step that was stopped and undone.
	StepCanceled = "canceled"
	// StepInvalid marks a node discarded by a rollback to an earlier step.
	StepInvalid = "invalid"
	// StepRunning marks a step that is currently executing.
	StepRunning = "running"
)

var (
	// ErrTimelineBusy is returned when a step is currently executing.
	ErrTimelineBusy = errors.New("timeline is busy with a running step")
	// ErrTimelineClosed is returned when the timeline was already committed or rolled back.
	ErrTimelineClosed = errors.New("timeline is already closed")
	// ErrTimelineTerminated is returned when the timeline was terminated.
	ErrTimelineTerminated = errors.New("timeline is terminated")
	// ErrExecutionNotActive is returned when the referenced execution is not running.
	ErrExecutionNotActive = errors.New("execution is not active")
	// ErrTransactionControl is returned for manual transaction/savepoint statements.
	ErrTransactionControl = errors.New("transaction control statements are managed by the timeline and not allowed as steps")
	// ErrInvalidStep is returned for a rollback target that is not a valid node.
	ErrInvalidStep = errors.New("rollback target is not a valid timeline step")
)

// TimelineStep is a single node on the execution timeline.
type TimelineStep struct {
	ID     int     `json:"id"`
	SQL    string  `json:"sql"`
	Status string  `json:"status"`
	Error  string  `json:"error,omitempty"`
	Result *Result `json:"result,omitempty"`
}

// TimelineState is a serializable snapshot of a timeline.
type TimelineState struct {
	ID         string          `json:"id"`
	Status     string          `json:"status"`
	Reason     string          `json:"reason,omitempty"`
	Generation uint64          `json:"generation"`
	Current    int             `json:"current_step"`
	Busy       bool            `json:"busy"`
	ExecID     uint64          `json:"exec_id,omitempty"`
	Steps      []*TimelineStep `json:"steps"`
}

// timelineExec tracks the in-flight step execution.
type timelineExec struct {
	id            uint64
	done          chan struct{}
	stopRequested bool
}

// Timeline manages a sequence of SQL steps executed inside a single
// transaction pinned to one database connection. Every successful step is
// anchored with a database savepoint so the timeline can roll back to any
// kept node without losing earlier steps.
type Timeline struct {
	mu        sync.Mutex
	client    *Client
	tx        *sqlx.Tx
	id        string
	status    string
	reason    string
	gen       uint64
	steps     []*TimelineStep
	current   int
	exec      *timelineExec
	execSeq   uint64
	pid       int
	termDone  chan struct{}
	termClose bool
}

// reTxControlStmt matches statements that manage transactions or savepoints.
var reTxControlStmt = regexp.MustCompile(`(?i)^\s*(begin|start|commit|rollback|abort|end|savepoint|release)\b`)

// containsTransactionControl reports whether the query tries to manage a
// transaction or savepoint manually, which timelines do not support.
func containsTransactionControl(query string) bool {
	q := reSlashComment.ReplaceAllString(query, "")
	q = reDashComment.ReplaceAllString(q, "")

	for _, stmt := range strings.Split(q, ";") {
		if reTxControlStmt.MatchString(stmt) {
			return true
		}
	}

	return false
}

func timelineSavepoint(step int) string {
	return fmt.Sprintf("pgweb_tl_step_%d", step)
}

func backgroundContext() (context.Context, context.CancelFunc) {
	return context.Background(), func() {}
}

// NewTimeline begins a new transaction timeline on the given client. The
// transaction is pinned to a single dedicated connection for its lifetime.
func NewTimeline(cl *Client) (*Timeline, error) {
	if cl == nil || cl.db == nil {
		return nil, errors.New("not connected")
	}

	id, err := securerandom.Uuid()
	if err != nil {
		return nil, err
	}

	// In read-only mode the whole transaction is started read-only.
	opts := &sql.TxOptions{}
	if command.Opts.ReadOnly || cl.readonly {
		opts.ReadOnly = true
	}

	// The transaction context is intentionally not tied to any request: the
	// timeline lives across requests and is ended explicitly.
	tx, err := cl.db.BeginTxx(context.Background(), opts)
	if err != nil {
		return nil, err
	}

	t := &Timeline{
		client:   cl,
		tx:       tx,
		id:       id,
		status:   TimelineActive,
		termDone: make(chan struct{}),
	}

	// Step 0 anchors the transaction start so rolling back to it undoes
	// every step while keeping the transaction open.
	if _, err := tx.ExecContext(context.Background(), "SAVEPOINT "+timelineSavepoint(0)); err != nil {
		tx.Rollback()
		return nil, err
	}
	t.steps = append(t.steps, &TimelineStep{ID: 0, Status: StepOK})

	// Remember the backend pid so a running step can be cancelled from a
	// different connection without killing the timeline connection.
	var pid int
	if err := tx.QueryRowxContext(context.Background(), "SELECT pg_backend_pid()").Scan(&pid); err != nil {
		tx.Rollback()
		return nil, err
	}
	t.pid = pid

	return t, nil
}

// ID returns the timeline identity.
func (t *Timeline) ID() string {
	t.mu.Lock()
	defer t.mu.Unlock()
	return t.id
}

// IsActive reports whether the timeline still accepts steps.
func (t *Timeline) IsActive() bool {
	t.mu.Lock()
	defer t.mu.Unlock()
	return t.status == TimelineActive
}

// State returns a consistent snapshot of the timeline.
func (t *Timeline) State() *TimelineState {
	t.mu.Lock()
	defer t.mu.Unlock()
	return t.stateLocked()
}

func (t *Timeline) stateLocked() *TimelineState {
	steps := make([]*TimelineStep, len(t.steps))
	for i, s := range t.steps {
		cp := *s
		steps[i] = &cp
	}

	state := &TimelineState{
		ID:         t.id,
		Status:     t.status,
		Reason:     t.reason,
		Generation: t.gen,
		Current:    t.current,
		Busy:       t.exec != nil,
		Steps:      steps,
	}
	if t.exec != nil {
		state.ExecID = t.exec.id
	}

	return state
}

// requireActiveLocked validates that a timeline operation may proceed.
func (t *Timeline) requireActiveLocked() error {
	switch t.status {
	case TimelineActive:
		if t.exec != nil {
			return ErrTimelineBusy
		}
		return nil
	case TimelineTerminating, TimelineTerminated:
		return ErrTimelineTerminated
	default:
		return ErrTimelineClosed
	}
}

// closeTermLocked releases waiters once the timeline is fully closed.
func (t *Timeline) closeTermLocked() {
	if !t.termClose {
		t.termClose = true
		close(t.termDone)
	}
}

// terminateLocked marks the timeline terminated, e.g. when the connection
// is lost and the kept prefix can no longer be preserved. The transaction
// is rolled back best-effort so the underlying connection is released.
func (t *Timeline) terminateLocked(reason string) {
	if t.status == TimelineTerminated {
		return
	}
	t.tx.Rollback() // nolint: errcheck
	t.status = TimelineTerminated
	t.reason = reason
	t.gen++
	t.closeTermLocked()
}

// Exec runs a single SQL statement as the next timeline step. A successful
// statement becomes a kept node anchored with a savepoint; a failed one is
// undone by rolling back to the current node, keeping earlier steps intact.
func (t *Timeline) Exec(query string) (*TimelineState, error) {
	query = strings.TrimSpace(query)

	t.mu.Lock()
	if err := t.requireActiveLocked(); err != nil {
		state := t.stateLocked()
		t.mu.Unlock()
		return state, err
	}
	if query == "" {
		state := t.stateLocked()
		t.mu.Unlock()
		return state, errors.New("query is empty")
	}
	if containsTransactionControl(query) {
		state := t.stateLocked()
		t.mu.Unlock()
		return state, ErrTransactionControl
	}
	if command.Opts.ReadOnly || t.client.readonly {
		if containsRestrictedKeywords(query) {
			state := t.stateLocked()
			t.mu.Unlock()
			return state, errors.New("query contains keywords not allowed in read-only mode")
		}
	}

	step := &TimelineStep{ID: len(t.steps), SQL: query, Status: StepRunning}
	t.steps = append(t.steps, step)
	t.execSeq++
	ex := &timelineExec{id: t.execSeq, done: make(chan struct{})}
	t.exec = ex
	t.mu.Unlock()

	// Steps run without a context timeout on purpose: cancelling the driver
	// context would kill the underlying connection (and the whole
	// transaction with it). Stopping a step uses server-side cancellation
	// instead, which keeps the transaction and earlier steps alive.
	res, err := t.client.queryOn(t.tx, backgroundContext, query)

	t.mu.Lock()
	defer t.mu.Unlock()

	if err == nil {
		if _, serr := t.tx.ExecContext(context.Background(), "SAVEPOINT "+timelineSavepoint(step.ID)); serr != nil {
			step.Status = StepError
			step.Error = serr.Error()
			t.terminateLocked(fmt.Sprintf("connection lost: %v", serr))
		} else {
			step.Status = StepOK
			step.Result = res
			t.current = step.ID
		}
	} else {
		var pqErr *pq.Error
		if errors.As(err, &pqErr) {
			// A statement-level error aborts only this step; roll back to
			// the current node so earlier steps stay usable.
			if _, rerr := t.tx.ExecContext(context.Background(), "ROLLBACK TO SAVEPOINT "+timelineSavepoint(t.current)); rerr != nil {
				t.terminateLocked(fmt.Sprintf("connection lost: %v", rerr))
			}
		} else {
			// Not a server-side error: the connection is broken and the
			// kept prefix can no longer be preserved.
			t.terminateLocked(fmt.Sprintf("connection lost: %v", err))
		}

		if ex.stopRequested || (pqErr != nil && pqErr.Code == "57014") {
			step.Status = StepCanceled
		} else {
			step.Status = StepError
		}
		step.Error = err.Error()
	}

	t.exec = nil
	close(ex.done)

	return t.stateLocked(), nil
}

// RollbackTo undoes all steps after the given node. Discarded nodes are
// kept on the timeline marked invalid and are never restored.
func (t *Timeline) RollbackTo(step int) (*TimelineState, error) {
	t.mu.Lock()
	defer t.mu.Unlock()

	if err := t.requireActiveLocked(); err != nil {
		return t.stateLocked(), err
	}
	if step < 0 || step >= len(t.steps) || t.steps[step].Status != StepOK {
		return t.stateLocked(), ErrInvalidStep
	}

	if _, err := t.tx.ExecContext(context.Background(), "ROLLBACK TO SAVEPOINT "+timelineSavepoint(step)); err != nil {
		var pqErr *pq.Error
		if !errors.As(err, &pqErr) {
			t.terminateLocked(fmt.Sprintf("connection lost: %v", err))
		}
		return t.stateLocked(), err
	}

	// The database dropped the savepoints above the target; mark the
	// matching nodes invalid so the page and the database stay in sync.
	for _, s := range t.steps[step+1:] {
		if s.Status == StepOK {
			s.Status = StepInvalid
		}
	}
	t.current = step
	t.gen++

	return t.stateLocked(), nil
}

// Commit commits the transaction and closes the timeline.
func (t *Timeline) Commit() (*TimelineState, error) {
	t.mu.Lock()
	defer t.mu.Unlock()

	if err := t.requireActiveLocked(); err != nil {
		return t.stateLocked(), err
	}

	if err := t.tx.Commit(); err != nil {
		t.terminateLocked(fmt.Sprintf("commit failed: %v", err))
		return t.stateLocked(), err
	}

	t.status = TimelineCommitted
	t.gen++
	t.closeTermLocked()

	return t.stateLocked(), nil
}

// Abort rolls the whole transaction back and closes the timeline.
func (t *Timeline) Abort() (*TimelineState, error) {
	t.mu.Lock()
	defer t.mu.Unlock()

	if err := t.requireActiveLocked(); err != nil {
		return t.stateLocked(), err
	}

	if err := t.tx.Rollback(); err != nil {
		t.terminateLocked(fmt.Sprintf("rollback failed: %v", err))
		return t.stateLocked(), err
	}

	t.status = TimelineRolledBack
	t.gen++
	t.closeTermLocked()

	return t.stateLocked(), nil
}

// Stop cancels the currently running step and blocks until the database
// confirmed the step was undone. A stop request carries the execution
// identity, so a stale stop can never cancel a newer step.
func (t *Timeline) Stop(execID uint64) (*TimelineState, error) {
	t.mu.Lock()
	if t.status != TimelineActive && t.status != TimelineTerminating {
		state := t.stateLocked()
		t.mu.Unlock()
		return state, ErrTimelineClosed
	}
	ex := t.exec
	if ex == nil || ex.id != execID {
		state := t.stateLocked()
		t.mu.Unlock()
		return state, ErrExecutionNotActive
	}
	ex.stopRequested = true
	t.mu.Unlock()

	t.cancelBackend()

	// Wait until the execution finished undoing the step before allowing
	// further operations on the timeline.
	<-ex.done

	return t.State(), nil
}

// Terminate ends the timeline regardless of its state: a running step is
// cancelled, the uncommitted transaction is rolled back, and only then is
// the timeline considered released. It is safe to call multiple times.
func (t *Timeline) Terminate(reason string) {
	t.mu.Lock()
	switch t.status {
	case TimelineTerminated, TimelineCommitted, TimelineRolledBack:
		t.mu.Unlock()
		<-t.termDone
		return
	}
	// Block new operations while termination is in progress.
	t.status = TimelineTerminating
	ex := t.exec
	if ex != nil {
		ex.stopRequested = true
	}
	t.mu.Unlock()

	if ex != nil {
		t.cancelBackend()
		<-ex.done
	}

	t.mu.Lock()
	// No step is in flight at this point, so the transaction handle is
	// safe to use. The connection itself is released by the caller.
	t.terminateLocked(reason)
	t.mu.Unlock()
}

// cancelBackend asks the server to cancel the query running on the
// timeline connection. It uses a separate pooled connection, so the
// timeline connection and its transaction survive the cancellation.
func (t *Timeline) cancelBackend() {
	if t.pid == 0 || t.client.db == nil {
		return
	}

	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()

	query := fmt.Sprintf("SELECT pg_cancel_backend(%d)", t.pid)
	if _, err := t.client.db.ExecContext(ctx, query); err != nil && command.Opts.Debug {
		log.Printf("timeline %s: failed to cancel backend %d: %v\n", t.id, t.pid, err)
	}
}
