package scs

import (
	"context"
	"errors"
	"net/http"
	"time"
)

// Errors returned by the nested savepoint API.
var (
	// ErrSavepointActive is returned when session data cannot be committed to
	// the store while one or more savepoints are open. Changes made inside a
	// savepoint are merged into the enclosing session when the savepoint is
	// committed, and are only written to the store once the outermost
	// savepoint (or, if no savepoint is used, the request) has ended.
	ErrSavepointActive = errors.New("scs: cannot commit session data to the store while a savepoint is active")

	// ErrNoSavepoint is returned by CommitSavepoint and RollbackSavepoint when
	// no savepoint has been started for the current request, or when the
	// supplied savepoint has already been ended.
	ErrNoSavepoint = errors.New("scs: no active savepoint")

	// ErrSavepointOrder is returned when a savepoint is committed or rolled
	// back while a more recently started savepoint is still open. Savepoints
	// must be ended in the reverse order in which they were started, like a
	// stack; no changes are discarded when this error is returned.
	ErrSavepointOrder = errors.New("scs: savepoints must be committed or rolled back in stack order")

	// ErrResponseAlreadyWritten is returned when a savepoint is started after
	// the response has already been committed. A savepoint must be started
	// before the response headers are written so that any deferred store
	// writes can still be performed for the request.
	ErrResponseAlreadyWritten = errors.New("scs: cannot start a savepoint after the response has been written")

	// ErrUnclosedSavepoint is used by the LoadAndSave middleware when the
	// request ends with one or more savepoints still open. It indicates a
	// programming error: the caller must explicitly commit or roll back every
	// savepoint so that changes are never silently discarded.
	ErrUnclosedSavepoint = errors.New("scs: the request ended with an unclosed savepoint; please call CommitSavepoint or RollbackSavepoint")
)

// SavepointID identifies a savepoint started with BeginSavepoint. It is passed
// to CommitSavepoint or RollbackSavepoint to verify that savepoints are ended
// in stack order. The zero value is never a valid savepoint ID.
type SavepointID int

// snapshot is an immutable copy of the session state captured when a savepoint
// is started. The values map is round-tripped through the session Codec so
// that slices and nested maps are deep-copied: mutating a value retrieved with
// Get after the snapshot was taken does not alter the snapshot, and rolling
// back restores the exact values present when the savepoint began.
type snapshot struct {
	id             SavepointID
	token          string
	deadline       time.Time
	expiry         time.Time
	status         Status
	values         map[string]interface{}
	pendingDeletes []string
}

func (s *SessionManager) snapshotSession(sd *sessionData, id SavepointID) (*snapshot, error) {
	values, err := s.cloneValues(sd.deadline, sd.values)
	if err != nil {
		return nil, err
	}

	pendingDeletes := make([]string, len(sd.pendingDeletes))
	copy(pendingDeletes, sd.pendingDeletes)

	return &snapshot{
		id:             id,
		token:          sd.token,
		deadline:       sd.deadline,
		expiry:         sd.expiry,
		status:         sd.status,
		values:         values,
		pendingDeletes: pendingDeletes,
	}, nil
}

// cloneValues returns a deep copy of values by encoding and decoding them with
// the configured Codec. An empty map is returned without invoking the Codec.
// A Codec error is surfaced to the caller before any savepoint is created.
func (s *SessionManager) cloneValues(deadline time.Time, values map[string]interface{}) (map[string]interface{}, error) {
	if len(values) == 0 {
		return make(map[string]interface{}), nil
	}

	b, err := s.Codec.Encode(deadline, values)
	if err != nil {
		return nil, err
	}

	_, cloned, err := s.Codec.Decode(b)
	if err != nil {
		return nil, err
	}

	return cloned, nil
}

func (snap *snapshot) restore(sd *sessionData) {
	sd.token = snap.token
	sd.deadline = snap.deadline
	sd.expiry = snap.expiry
	sd.status = snap.status
	sd.values = snap.values
	sd.pendingDeletes = snap.pendingDeletes
}

// BeginSavepoint starts a nested, in-request savepoint. A deep copy of the
// current session state is taken through the session Codec; if any value
// cannot be encoded, the error is returned and no savepoint is created.
//
// Savepoints nest like a stack. Changes made after beginning a savepoint can
// be discarded with RollbackSavepoint, or merged into the enclosing session
// with CommitSavepoint. Committing an inner savepoint does not write anything
// to the store: store writes and token deletions are deferred until the
// outermost savepoint has been committed (or until the request finishes
// without an active savepoint).
func (s *SessionManager) BeginSavepoint(ctx context.Context) (SavepointID, error) {
	sd := s.getSessionDataFromContext(ctx)

	sd.mu.Lock()
	defer sd.mu.Unlock()

	if sd.responseWritten {
		return 0, ErrResponseAlreadyWritten
	}

	sd.nextSavepointID++
	id := SavepointID(sd.nextSavepointID)

	snap, err := s.snapshotSession(sd, id)
	if err != nil {
		return 0, err
	}

	sd.savepoints = append(sd.savepoints, snap)
	return id, nil
}

// CommitSavepoint merges the changes made since the savepoint identified by id
// began into the enclosing session (or the request itself if it is the
// outermost savepoint). No data is written to the store by an inner commit.
// When the outermost savepoint is committed, any token deletions deferred by
// RenewToken or Destroy inside it are performed using the store.
//
// An error is returned without discarding anything if id does not identify the
// most recently started open savepoint, or if no savepoint is active.
func (s *SessionManager) CommitSavepoint(ctx context.Context, id SavepointID) error {
	sd := s.getSessionDataFromContext(ctx)

	sd.mu.Lock()

	if len(sd.savepoints) == 0 {
		sd.mu.Unlock()
		return ErrNoSavepoint
	}

	top := sd.savepoints[len(sd.savepoints)-1]
	if top.id != id {
		sd.mu.Unlock()
		return ErrSavepointOrder
	}

	sd.savepoints = sd.savepoints[:len(sd.savepoints)-1]
	outermost := len(sd.savepoints) == 0

	if !outermost {
		sd.mu.Unlock()
		return nil
	}

	// The outermost savepoint is closed: perform the token deletions that
	// RenewToken and Destroy deferred while it was open. On error the queue is
	// left intact so a later Commit can retry; store deletes are idempotent.
	err := s.flushPendingDeletes(ctx, sd)
	sd.mu.Unlock()
	return err
}

// RollbackSavepoint restores the session state captured when the savepoint
// identified by id began, discarding every change made since then (including
// changes in inner savepoints that were committed into it). Token deletions
// deferred by RenewToken or Destroy inside the savepoint are cancelled, so a
// token that the client is still presenting is never deleted.
//
// An error is returned without changing anything if id does not identify the
// most recently started open savepoint, or if no savepoint is active.
func (s *SessionManager) RollbackSavepoint(ctx context.Context, id SavepointID) error {
	sd := s.getSessionDataFromContext(ctx)

	sd.mu.Lock()
	defer sd.mu.Unlock()

	if len(sd.savepoints) == 0 {
		return ErrNoSavepoint
	}

	top := sd.savepoints[len(sd.savepoints)-1]
	if top.id != id {
		return ErrSavepointOrder
	}

	sd.savepoints = sd.savepoints[:len(sd.savepoints)-1]
	top.restore(sd)

	return nil
}

// savepointsActive reports whether one or more savepoints are currently open.
func (s *SessionManager) savepointsActive(ctx context.Context) bool {
	sd := s.getSessionDataFromContext(ctx)

	sd.mu.Lock()
	defer sd.mu.Unlock()

	return len(sd.savepoints) > 0
}

// markResponseWritten records that the response headers have been committed.
// It is called by the session response writer before the first Write or
// WriteHeader.
func (s *SessionManager) markResponseWritten(r *http.Request) {
	sd := s.getSessionDataFromContext(r.Context())

	sd.mu.Lock()
	sd.responseWritten = true
	sd.mu.Unlock()
}

// queueTokenDelete deletes token immediately when no savepoint is open
// (preserving the pre-savepoint behavior), or records it so that the deletion
// is flushed when the outermost savepoint is committed. The caller must hold
// sd.mu.
func (s *SessionManager) queueTokenDelete(ctx context.Context, sd *sessionData, token string) error {
	if token == "" {
		return nil
	}

	if len(sd.savepoints) > 0 {
		sd.pendingDeletes = append(sd.pendingDeletes, token)
		return nil
	}

	return s.doStoreDelete(ctx, token)
}

// flushPendingDeletes performs any token deletions left over after savepoints
// have been closed. On error the queue is left intact so the deletion can be
// retried; store deletes are idempotent. The caller must hold sd.mu.
func (s *SessionManager) flushPendingDeletes(ctx context.Context, sd *sessionData) error {
	for _, token := range sd.pendingDeletes {
		if err := s.doStoreDelete(ctx, token); err != nil {
			return err
		}
	}
	sd.pendingDeletes = nil
	return nil
}
