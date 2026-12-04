package webauthn

import (
	"context"
	"fmt"
	"sync"
	"sync/atomic"
)

// MemoryAtomicLoginBarriers optional hooks used by [MemoryAtomicLoginStore] to pause at well defined points of an
// atomic login. Tests wire the returned channels to deterministic goroutine rendezvous points so concurrent
// interleavings can be arranged with barriers instead of timed sleeps. A nil hook, or a hook that returns a nil
// channel, means the store does not wait.
type MemoryAtomicLoginBarriers struct {
	// AfterRead is invoked after [AtomicLoginStore.GetLoginData] has taken its snapshot. The store waits on the
	// returned channel before handing the snapshot back to the caller.
	AfterRead func(challenge string) <-chan struct{}

	// BeforeCommit is invoked from within [AtomicLoginStore.CommitAtomicLogin] while the store lock is held and before
	// any state is inspected or changed. The store waits on the returned channel before applying the atomic
	// challenge/version checks, which lets tests pin the exact order of competing commits.
	BeforeCommit func(challenge string) <-chan struct{}
}

// MemoryAtomicLoginStore is a database-free, in-memory implementation of [AtomicLoginStore]. It performs the challenge
// consumption, optimistic credential version check and credential replacement as a single critical section, and is
// safe for concurrent use. It is intended for tests and examples; production code should back [AtomicLoginStore] with
// its own persistence layer.
type MemoryAtomicLoginStore struct {
	mu sync.RWMutex

	users       map[string]*memoryUser
	sessions    map[string]SessionData
	credentials map[string]*memoryCredentialRecord
	consumed    map[string]struct{}

	// FailCommit, when set and returning a non-nil error, makes the matching CommitAtomicLogin call fail without
	// consuming the challenge or touching the credential, modelling a storage outage.
	FailCommit func(challenge string, expectedVersion any) error

	// Barriers optionally synchronises individual store operations with a test.
	Barriers *MemoryAtomicLoginBarriers

	getLoginDataCalls atomic.Int64
	commitCalls       atomic.Int64
}

type memoryUser struct {
	id          []byte
	name        string
	displayName string
	credentials []Credential
}

func (user *memoryUser) WebAuthnID() []byte {
	return append([]byte(nil), user.id...)
}

func (user *memoryUser) WebAuthnName() string {
	return user.name
}

func (user *memoryUser) WebAuthnDisplayName() string {
	return user.displayName
}

func (user *memoryUser) WebAuthnCredentials() []Credential {
	credentials := make([]Credential, len(user.credentials))

	for i, credential := range user.credentials {
		credentials[i] = *cloneCredential(&credential)
	}

	return credentials
}

type memoryCredentialRecord struct {
	credential Credential
	version    uint64
}

// NewMemoryAtomicLoginStore returns an empty [MemoryAtomicLoginStore].
func NewMemoryAtomicLoginStore() *MemoryAtomicLoginStore {
	return &MemoryAtomicLoginStore{
		users:       map[string]*memoryUser{},
		sessions:    map[string]SessionData{},
		credentials: map[string]*memoryCredentialRecord{},
		consumed:    map[string]struct{}{},
	}
}

// PutUser stores (or replaces) a user, deep copying its identifier and credentials.
func (store *MemoryAtomicLoginStore) PutUser(user User) {
	store.mu.Lock()
	defer store.mu.Unlock()

	store.users[string(user.WebAuthnID())] = &memoryUser{
		id:          append([]byte(nil), user.WebAuthnID()...),
		name:        user.WebAuthnName(),
		displayName: user.WebAuthnDisplayName(),
		credentials: user.WebAuthnCredentials(),
	}
}

// PutSession stores (or replaces) the session data for a challenge.
func (store *MemoryAtomicLoginStore) PutSession(session SessionData) {
	store.mu.Lock()
	defer store.mu.Unlock()

	store.sessions[session.Challenge] = cloneSession(session)
}

// PutCredential stores (or replaces) a credential record at the given version.
func (store *MemoryAtomicLoginStore) PutCredential(credential Credential, version uint64) {
	store.mu.Lock()
	defer store.mu.Unlock()

	store.credentials[string(credential.ID)] = &memoryCredentialRecord{
		credential: *cloneCredential(&credential),
		version:    version,
	}
}

// GetLoginDataCalls reports how many [AtomicLoginStore.GetLoginData] calls the store has served.
func (store *MemoryAtomicLoginStore) GetLoginDataCalls() int {
	return int(store.getLoginDataCalls.Load())
}

// CommitCalls reports how many [AtomicLoginStore.CommitAtomicLogin] calls the store has served.
func (store *MemoryAtomicLoginStore) CommitCalls() int {
	return int(store.commitCalls.Load())
}

// IsChallengeConsumed reports whether a challenge has been consumed by a successful commit.
func (store *MemoryAtomicLoginStore) IsChallengeConsumed(challenge string) bool {
	store.mu.RLock()
	defer store.mu.RUnlock()

	_, ok := store.consumed[challenge]

	return ok
}

// StoredCredential returns a deep copy of the credential stored for credentialID together with its version.
func (store *MemoryAtomicLoginStore) StoredCredential(credentialID []byte) (credential Credential, version uint64, ok bool) {
	store.mu.RLock()
	defer store.mu.RUnlock()

	record, exists := store.credentials[string(credentialID)]
	if !exists {
		return Credential{}, 0, false
	}

	return *cloneCredential(&record.credential), record.version, true
}

// GetLoginData implements [AtomicLoginStore].
func (store *MemoryAtomicLoginStore) GetLoginData(_ context.Context, userID, challenge string, credentialID []byte) (read AtomicLoginRead, err error) {
	store.mu.RLock()

	store.getLoginDataCalls.Add(1)

	user, ok := store.users[userID]
	if !ok {
		store.mu.RUnlock()

		return AtomicLoginRead{}, fmt.Errorf("atomic login store: user %q was not found", userID)
	}

	session, ok := store.sessions[challenge]
	if !ok {
		store.mu.RUnlock()

		return AtomicLoginRead{}, fmt.Errorf("atomic login store: session for the challenge was not found")
	}

	record, ok := store.credentials[string(credentialID)]
	if !ok {
		store.mu.RUnlock()

		return AtomicLoginRead{}, fmt.Errorf("atomic login store: credential %x was not found", credentialID)
	}

	read = AtomicLoginRead{
		User: &memoryUser{
			id:          append([]byte(nil), user.id...),
			name:        user.name,
			displayName: user.displayName,
			credentials: user.WebAuthnCredentials(),
		},
		Session:    cloneSession(session),
		Credential: *cloneCredential(&record.credential),
		Version:    record.version,
	}

	barriers := store.Barriers

	store.mu.RUnlock()

	// Wait outside the lock so a parked read cannot deadlock against a commit barrier.
	if barriers != nil && barriers.AfterRead != nil {
		if wait := barriers.AfterRead(challenge); wait != nil {
			<-wait
		}
	}

	return read, nil
}

// CommitAtomicLogin implements [AtomicLoginStore].
func (store *MemoryAtomicLoginStore) CommitAtomicLogin(_ context.Context, challenge string, expectedVersion any, updatedCredential *Credential) error {
	store.mu.Lock()
	defer store.mu.Unlock()

	store.commitCalls.Add(1)

	if store.Barriers != nil && store.Barriers.BeforeCommit != nil {
		if wait := store.Barriers.BeforeCommit(challenge); wait != nil {
			<-wait
		}
	}

	if store.FailCommit != nil {
		if err := store.FailCommit(challenge, expectedVersion); err != nil {
			return err
		}
	}

	if _, ok := store.consumed[challenge]; ok {
		return fmt.Errorf("%w: challenge %q", ErrChallengeAlreadyConsumed, challenge)
	}

	record, ok := store.credentials[string(updatedCredential.ID)]
	if !ok {
		return fmt.Errorf("atomic login store: credential %x was not found during commit", updatedCredential.ID)
	}

	if record.version != expectedVersion {
		return fmt.Errorf("%w: credential %x is at version %v, expected %v", ErrCredentialVersionConflict, updatedCredential.ID, record.version, expectedVersion)
	}

	// Both checks passed: apply the challenge consumption and the new credential state together.
	store.consumed[challenge] = struct{}{}

	record.credential = *cloneCredential(updatedCredential)
	record.version++

	return nil
}

func cloneSession(session SessionData) SessionData {
	clone := session

	if session.UserID != nil {
		clone.UserID = append([]byte(nil), session.UserID...)
	}

	if session.AllowedCredentialIDs != nil {
		clone.AllowedCredentialIDs = make([][]byte, len(session.AllowedCredentialIDs))

		for i, id := range session.AllowedCredentialIDs {
			clone.AllowedCredentialIDs[i] = append([]byte(nil), id...)
		}
	}

	return clone
}
