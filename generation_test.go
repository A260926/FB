// Copyright IBM Corp. 2016, 2026
// SPDX-License-Identifier: MPL-2.0

package plugin

import (
	"context"
	"errors"
	"fmt"
	"io"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/hashicorp/go-hclog"
)

// This file contains deterministic, in-process tests for GenerationManager.
// They drive the manager through a fake genBackend whose phases and blocked
// calls are controlled by channels/barriers, so the concurrency rules
// (optimistic publish conflict, lease refcounting, drain timeout, crash
// isolation and Close interleaving) are checked without binding sockets or
// spawning processes. The real subprocess/net-rpc/gRPC wiring is exercised
// in generation_demo_test.go.

// gmDiscardLogger is a quiet logger for manager tests.
func gmDiscardLogger() hclog.Logger {
	return hclog.New(&hclog.LoggerOptions{Level: hclog.Off, Output: io.Discard})
}

// gmFakePlugin is the plugin object a fake backend dispenses. Its Block
// method stands in for a long business call and is gated by the backend's
// barriers.
type gmFakePlugin struct {
	backend *gmFakeBackend
	label   string
}

// Label identifies the generation the plugin belongs to.
func (p *gmFakePlugin) Label() string { return p.label }

// Block emulates a business call that spans the lease lifetime. It returns
// nil when the test releases the block barrier; if the generation ends
// (crash or forced shutdown) while the call is in flight it returns an
// error, mirroring the original RPC failure a real caller would observe.
func (p *gmFakePlugin) Block(ctx context.Context) error {
	p.backend.blockEnteredOnce.Do(func() { close(p.backend.blockEntered) })
	select {
	case <-p.backend.blockRelease:
		return nil
	case <-p.backend.ended:
		return errors.New("gm fake: plugin connection lost")
	case <-ctx.Done():
		return ctx.Err()
	}
}

// gmFakeBackend is a controllable genBackend.
type gmFakeBackend struct {
	label string

	// Phase failures; nil means the phase succeeds.
	startErr    error
	connectErr  error
	pingErr     error
	dispenseErr error

	// Phase barriers; when non-nil the phase blocks until the barrier channel
	// is closed, the context is canceled, or the backend ends.
	startBarrier    <-chan struct{}
	connectBarrier  <-chan struct{}
	pingBarrier     <-chan struct{}
	dispenseBarrier <-chan struct{}

	startStarted atomic.Bool

	shutdownCalls atomic.Int32
	shutdownOnce  sync.Once
	shutdownDone  chan struct{}

	endOnce sync.Once
	ended   chan struct{}

	blockEnteredOnce sync.Once
	blockEntered     chan struct{}
	blockRelease     chan struct{}

	dispenseCalls atomic.Int32
}

func newGMFakeBackend(label string) *gmFakeBackend {
	return &gmFakeBackend{
		label:        label,
		shutdownDone: make(chan struct{}),
		ended:        make(chan struct{}),
		blockEntered: make(chan struct{}),
		blockRelease: make(chan struct{}),
	}
}

func (b *gmFakeBackend) phase(ctx context.Context, barrier <-chan struct{}) error {
	if barrier == nil {
		return nil
	}
	select {
	case <-barrier:
		return nil
	case <-ctx.Done():
		return ctx.Err()
	case <-b.ended:
		return errors.New("gm fake: backend ended")
	}
}

func (b *gmFakeBackend) Start(ctx context.Context) error {
	b.startStarted.Store(true)
	if err := b.phase(ctx, b.startBarrier); err != nil {
		return err
	}
	return b.startErr
}

func (b *gmFakeBackend) Connect(ctx context.Context) error {
	if err := b.phase(ctx, b.connectBarrier); err != nil {
		return err
	}
	return b.connectErr
}

func (b *gmFakeBackend) Ping(ctx context.Context) error {
	if err := b.phase(ctx, b.pingBarrier); err != nil {
		return err
	}
	return b.pingErr
}

func (b *gmFakeBackend) Dispense(ctx context.Context, _ string) (interface{}, error) {
	b.dispenseCalls.Add(1)
	if err := b.phase(ctx, b.dispenseBarrier); err != nil {
		return nil, err
	}
	if b.dispenseErr != nil {
		return nil, b.dispenseErr
	}
	return &gmFakePlugin{backend: b, label: b.label}, nil
}

func (b *gmFakeBackend) Shutdown() {
	b.shutdownCalls.Add(1)
	b.endOnce.Do(func() { close(b.ended) })
	b.shutdownOnce.Do(func() { close(b.shutdownDone) })
}

func (b *gmFakeBackend) Done() <-chan struct{} { return b.ended }

// Crash simulates an unexpected plugin process exit without a manager-initiated
// shutdown.
func (b *gmFakeBackend) Crash() {
	b.endOnce.Do(func() { close(b.ended) })
}

// ReleaseBlock unblocks in-flight Block calls.
func (b *gmFakeBackend) ReleaseBlock() {
	select {
	case <-b.blockRelease:
	default:
		close(b.blockRelease)
	}
}

func (b *gmFakeBackend) WaitBlockEntered(t *testing.T) {
	t.Helper()
	gmWaitChan(t, b.blockEntered, 5*time.Second, "block call entered")
}

func (b *gmFakeBackend) WaitShutdown(t *testing.T) {
	t.Helper()
	gmWaitChan(t, b.shutdownDone, 5*time.Second, "backend shutdown")
}

// gmFakeRegistry records every fake backend a manager's seam created.
type gmFakeRegistry struct {
	mu    sync.Mutex
	fakes []*gmFakeBackend
}

func (r *gmFakeRegistry) add(b *gmFakeBackend) {
	r.mu.Lock()
	r.fakes = append(r.fakes, b)
	r.mu.Unlock()
}

func (r *gmFakeRegistry) at(i int) *gmFakeBackend {
	r.mu.Lock()
	defer r.mu.Unlock()
	return r.fakes[i]
}

func gmNewFakeManager(t *testing.T, drainTimeout time.Duration, makeFake func(id uint64) *gmFakeBackend) (*GenerationManager, *gmFakeRegistry) {
	t.Helper()
	m, err := NewGenerationManager(GenerationManagerConfig{
		PluginName:   "test-plugin",
		DrainTimeout: drainTimeout,
		Logger:       gmDiscardLogger(),
	})
	if err != nil {
		t.Fatalf("NewGenerationManager: %v", err)
	}
	r := &gmFakeRegistry{}
	m.newBackend = func(_ context.Context, id uint64, _ func(context.Context, uint64) (*Client, error)) (genBackend, error) {
		var b *gmFakeBackend
		if makeFake != nil {
			b = makeFake(id)
		} else {
			b = newGMFakeBackend(fmt.Sprintf("g%d", id))
		}
		r.add(b)
		return b, nil
	}
	t.Cleanup(func() { _ = m.Close() })
	return m, r
}

// gmDummyFactory is passed to Prepare when the backend seam ignores clients.
func gmDummyFactory(context.Context, uint64) (*Client, error) { return nil, nil }

func gmPrepare(t *testing.T, m *GenerationManager) *Candidate {
	t.Helper()
	c, err := m.Prepare(context.Background(), gmDummyFactory)
	if err != nil {
		t.Fatalf("Prepare: %v", err)
	}
	return c
}

func gmPublish(t *testing.T, m *GenerationManager, c *Candidate) *Generation {
	t.Helper()
	g, err := m.Publish(c)
	if err != nil {
		t.Fatalf("Publish: %v", err)
	}
	return g
}

func gmAcquire(t *testing.T, m *GenerationManager) *Lease {
	t.Helper()
	l, err := m.Acquire(context.Background())
	if err != nil {
		t.Fatalf("Acquire: %v", err)
	}
	return l
}

func gmFakePluginFromLease(t *testing.T, l *Lease) *gmFakePlugin {
	t.Helper()
	p, ok := l.Plugin().(*gmFakePlugin)
	if !ok {
		t.Fatalf("unexpected plugin type %T", l.Plugin())
	}
	return p
}

func gmWaitChan(t *testing.T, ch <-chan struct{}, timeout time.Duration, msg string) {
	t.Helper()
	select {
	case <-ch:
	case <-time.After(timeout):
		t.Fatalf("timed out waiting for %s", msg)
	}
}

func gmWaitFor(t *testing.T, timeout time.Duration, cond func() bool, msg string) {
	t.Helper()
	deadline := time.Now().Add(timeout)
	for time.Now().Before(deadline) {
		if cond() {
			return
		}
		time.Sleep(2 * time.Millisecond)
	}
	t.Fatalf("timed out waiting for condition: %s", msg)
}

func gmBlockAsync(p *gmFakePlugin) <-chan error {
	ch := make(chan error, 1)
	go func() { ch <- p.Block(context.Background()) }()
	return ch
}

// TestGenerationManager_ConfigValidation checks required configuration and
// rejection of Reattach clients (the manager only takes over self-started
// Clients).
func TestGenerationManager_ConfigValidation(t *testing.T) {
	if _, err := NewGenerationManager(GenerationManagerConfig{}); err == nil {
		t.Fatal("expected error for empty PluginName")
	}

	m, err := NewGenerationManager(GenerationManagerConfig{
		PluginName: "test",
		Logger:     gmDiscardLogger(),
	})
	if err != nil {
		t.Fatal(err)
	}
	defer func() { _ = m.Close() }()

	// The production backend wiring must reject Reattach configs.
	_, err = m.Prepare(context.Background(), func(context.Context, uint64) (*Client, error) {
		return NewClient(&ClientConfig{
			Reattach: &ReattachConfig{Protocol: ProtocolNetRPC, Addr: &fakeAddr{}},
			Logger:   gmDiscardLogger(),
		}), nil
	})
	if !errors.Is(err, ErrReattachNotManaged) {
		t.Fatalf("expected ErrReattachNotManaged, got %v", err)
	}
}

// fakeAddr is a minimal net.Addr for config-only tests.
type fakeAddr struct{}

func (fakeAddr) Network() string { return "unix" }
func (fakeAddr) String() string  { return "/nonexistent/fake-plugin.sock" }

// TestGenerationManager_ReadinessFailureCleansCandidate verifies that a
// failure at any readiness gate cleans the candidate while the current
// generation keeps serving.
func TestGenerationManager_ReadinessFailureCleansCandidate(t *testing.T) {
	cases := []struct {
		name   string
		fail   func(b *gmFakeBackend)
		errSub string
	}{
		{"handshake", func(b *gmFakeBackend) { b.startErr = errors.New("bad magic cookie") }, "handshake failed"},
		{"connect", func(b *gmFakeBackend) { b.connectErr = errors.New("dial refused") }, "create RPC client failed"},
		{"ping", func(b *gmFakeBackend) { b.pingErr = errors.New("ping timeout") }, "ping failed"},
		{"dispense", func(b *gmFakeBackend) { b.dispenseErr = errors.New("unknown plugin type") }, `dispense "test-plugin" failed`},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			m, r := gmNewFakeManager(t, time.Second, func(id uint64) *gmFakeBackend {
				b := newGMFakeBackend(fmt.Sprintf("g%d", id))
				if id == 2 {
					tc.fail(b)
				}
				return b
			})

			// Healthy current generation id 1.
			c1 := gmPrepare(t, m)
			g1 := gmPublish(t, m, c1)
			if g1.ID() != 1 {
				t.Fatalf("first generation id = %d, want 1", g1.ID())
			}
			l1 := gmAcquire(t, m)
			if p := gmFakePluginFromLease(t, l1); p.Label() != "g1" {
				t.Fatalf("label = %q, want g1", p.Label())
			}
			l1.Release()

			// Failing candidate id 2.
			_, err := m.Prepare(context.Background(), gmDummyFactory)
			if err == nil || !strings.Contains(err.Error(), tc.errSub) {
				t.Fatalf("Prepare error = %v, want substring %q", err, tc.errSub)
			}

			bad := r.at(1) // registry index 1 == generation id 2
			gmWaitFor(t, 2*time.Second, func() bool { return bad.shutdownCalls.Load() == 1 }, "failed candidate cleaned up")

			// Current generation still serves.
			l2, err := m.Acquire(context.Background())
			if err != nil {
				t.Fatalf("current generation should still be available: %v", err)
			}
			if p := gmFakePluginFromLease(t, l2); p.Label() != "g1" {
				t.Fatalf("label = %q, want g1", p.Label())
			}
			l2.Release()

			if err := m.Close(); err != nil {
				t.Fatal(err)
			}
			gmWaitFor(t, 2*time.Second, func() bool { return r.at(0).shutdownCalls.Load() == 1 }, "current generation closed")
		})
	}
}

// TestGenerationManager_Conflict verifies the optimistic compare-and-swap:
// two candidates prepared against the same base, the first publish wins and
// the stale candidate is destroyed with ErrGenerationConflict.
func TestGenerationManager_Conflict(t *testing.T) {
	m, r := gmNewFakeManager(t, time.Second, nil)

	_ = gmPublish(t, m, gmPrepare(t, m))

	cA := gmPrepare(t, m) // base 1, id 2
	cB := gmPrepare(t, m) // base 1, id 3

	gA := gmPublish(t, m, cA)
	if gA.ID() != 2 {
		t.Fatalf("winner id = %d, want 2", gA.ID())
	}

	_, err := m.Publish(cB)
	if !errors.Is(err, ErrGenerationConflict) {
		t.Fatalf("Publish stale candidate err = %v, want ErrGenerationConflict", err)
	}

	stale := r.at(2) // id 3
	gmWaitFor(t, 2*time.Second, func() bool { return stale.shutdownCalls.Load() == 1 }, "stale candidate destroyed")
	if r.at(1).shutdownCalls.Load() != 0 {
		t.Fatal("winning candidate must not be shut down")
	}
	if cur := m.Current(); cur == nil || cur.ID() != 2 {
		t.Fatalf("current = %v, want generation 2", cur)
	}

	// The winner serves new acquires.
	l := gmAcquire(t, m)
	if p := gmFakePluginFromLease(t, l); p.Label() != "g2" {
		t.Fatalf("label = %q, want g2", p.Label())
	}
	l.Release()

	if err := m.Close(); err != nil {
		t.Fatal(err)
	}
}

// TestGenerationManager_ConflictRace hammers concurrent publishes of many
// candidates all based on the same current generation: exactly one wins and
// every loser is destroyed. Run with -race.
func TestGenerationManager_ConflictRace(t *testing.T) {
	m, r := gmNewFakeManager(t, time.Second, nil)
	g0 := gmPublish(t, m, gmPrepare(t, m)) // id 1
	_ = g0

	const n = 24
	cands := make([]*Candidate, n)
	for i := range cands {
		cands[i] = gmPrepare(t, m)
		if cands[i].BaseID() != 1 {
			t.Fatalf("candidate %d base = %d, want 1", cands[i].ID(), cands[i].BaseID())
		}
	}

	start := make(chan struct{})
	var wg sync.WaitGroup
	errs := make([]error, n)
	for i, c := range cands {
		wg.Add(1)
		go func(i int, c *Candidate) {
			defer wg.Done()
			<-start
			_, errs[i] = m.Publish(c)
		}(i, c)
	}
	close(start)
	wg.Wait()

	var wins, conflicts int
	for _, err := range errs {
		switch {
		case err == nil:
			wins++
		case errors.Is(err, ErrGenerationConflict):
			conflicts++
		default:
			t.Fatalf("unexpected Publish error: %v", err)
		}
	}
	if wins != 1 || conflicts != n-1 {
		t.Fatalf("wins=%d conflicts=%d, want 1/%d", wins, conflicts, n-1)
	}

	currentID := m.Current().ID()
	// Registry index 0 is generation 1; candidates are ids 2..n+1 at indices
	// 1..n.
	for i := 0; i < n; i++ {
		b := r.at(i + 1)
		id := uint64(i + 2)
		if id == currentID {
			if b.shutdownCalls.Load() != 0 {
				t.Fatalf("winning generation %d was shut down", id)
			}
		} else {
			gmWaitFor(t, 2*time.Second, func() bool { return b.shutdownCalls.Load() == 1 },
				fmt.Sprintf("loser generation %d destroyed", id))
		}
	}

	if err := m.Close(); err != nil {
		t.Fatal(err)
	}
}

// TestGenerationManager_DuplicateRelease verifies Release is repeatable and
// that a double Release cannot decrement the lease count twice or trigger an
// extra shutdown.
func TestGenerationManager_DuplicateRelease(t *testing.T) {
	m, r := gmNewFakeManager(t, time.Second, nil)

	g1 := gmPublish(t, m, gmPrepare(t, m))
	lease := gmAcquire(t, m)
	if lease.GenerationID() != g1.ID() {
		t.Fatalf("lease gen = %d, want %d", lease.GenerationID(), g1.ID())
	}

	// Publish gen 2 while the gen-1 lease is still held.
	g2 := gmPublish(t, m, gmPrepare(t, m))
	if g2.ID() != 2 {
		t.Fatalf("second generation id = %d, want 2", g2.ID())
	}

	old := r.at(0)
	if old.shutdownCalls.Load() != 0 {
		t.Fatal("old generation must stay alive while its lease is held")
	}

	// Repeated Release calls must be idempotent.
	lease.Release()
	lease.Release()
	lease.Release()

	gmWaitFor(t, 2*time.Second, func() bool { return old.shutdownCalls.Load() == 1 }, "old generation shut after release")
	if old.shutdownCalls.Load() != 1 {
		t.Fatalf("old backend shutdown calls = %d, want 1", old.shutdownCalls.Load())
	}
	if g1.g.leases != 0 {
		t.Fatalf("old generation lease count = %d, want 0", g1.g.leases)
	}

	// New generation is untouched and still serves.
	newB := r.at(1)
	if newB.shutdownCalls.Load() != 0 {
		t.Fatal("new generation must not be shut down")
	}
	l2 := gmAcquire(t, m)
	if p := gmFakePluginFromLease(t, l2); p.Label() != "g2" {
		t.Fatalf("label = %q, want g2", p.Label())
	}
	l2.Release()

	// Releasing an already-released lease again after shutdown is harmless.
	lease.Release()

	if err := m.Close(); err != nil {
		t.Fatal(err)
	}
	gmWaitFor(t, 2*time.Second, func() bool { return newB.shutdownCalls.Load() == 1 }, "new generation closed")
}

// TestGenerationManager_DrainOnLastRelease is the in-process version of the
// old-call-blocked/new-generation-served demo: the old blocked call and lease
// outlive the publish, and the old process stops only after the barrier is
// released and the lease returned.
func TestGenerationManager_DrainOnLastRelease(t *testing.T) {
	m, r := gmNewFakeManager(t, 5*time.Second, nil)

	_ = gmPublish(t, m, gmPrepare(t, m))
	leaseOld := gmAcquire(t, m)
	pOld := gmFakePluginFromLease(t, leaseOld)
	blockErr := gmBlockAsync(pOld)
	bOld := r.at(0)
	bOld.WaitBlockEntered(t)

	// Switch to gen 2 while the old call is blocked.
	g2 := gmPublish(t, m, gmPrepare(t, m))
	leaseNew := gmAcquire(t, m)
	pNew := gmFakePluginFromLease(t, leaseNew)
	if pNew.Label() != "g2" || leaseNew.GenerationID() != g2.ID() {
		t.Fatalf("new lease bound to %s gen %d", pNew.Label(), leaseNew.GenerationID())
	}
	// The new generation serves a fresh call immediately (Label is the
	// non-blocking readiness-style call).
	if got := pNew.Label(); got != "g2" {
		t.Fatalf("new generation Label = %q, want g2", got)
	}
	leaseNew.Release()

	// The old call is still blocked and the old process is alive.
	select {
	case err := <-blockErr:
		t.Fatalf("old blocked call returned before barrier release: %v", err)
	case <-time.After(150 * time.Millisecond):
	}
	if bOld.shutdownCalls.Load() != 0 {
		t.Fatal("old generation must not shut while lease is held")
	}

	// Release the business barrier; the old call completes with no error.
	bOld.ReleaseBlock()
	select {
	case err := <-blockErr:
		if err != nil {
			t.Fatalf("old blocked call error = %v, want nil", err)
		}
	case <-time.After(2 * time.Second):
		t.Fatal("old blocked call did not return after barrier release")
	}

	// Only now release the lease; the old generation drains and stops.
	leaseOld.Release()
	bOld.WaitShutdown(t)

	if r.at(1).shutdownCalls.Load() != 0 {
		t.Fatal("new generation must remain running")
	}

	if err := m.Close(); err != nil {
		t.Fatal(err)
	}
}

// TestGenerationManager_DrainTimeoutForceEnd verifies the drain deadline:
// a generation with a stuck lease is force-ended when DrainTimeout elapses,
// and the in-flight call exits with the connection error.
func TestGenerationManager_DrainTimeoutForceEnd(t *testing.T) {
	m, r := gmNewFakeManager(t, 80*time.Millisecond, nil)

	_ = gmPublish(t, m, gmPrepare(t, m))
	leaseOld := gmAcquire(t, m)
	pOld := gmFakePluginFromLease(t, leaseOld)
	blockErr := gmBlockAsync(pOld)
	bOld := r.at(0)
	bOld.WaitBlockEntered(t)

	g2 := gmPublish(t, m, gmPrepare(t, m))
	_ = g2

	// The drain deadline fires and force-ends the old generation.
	bOld.WaitShutdown(t)

	select {
	case err := <-blockErr:
		if err == nil {
			t.Fatal("blocked call should fail when the old generation is force-ended")
		}
	case <-time.After(2 * time.Second):
		t.Fatal("blocked call did not return after force end")
	}

	// Releasing the lease after force shutdown is safe.
	leaseOld.Release()

	// New generation is unaffected.
	bNew := r.at(1)
	if bNew.shutdownCalls.Load() != 0 {
		t.Fatal("new generation must not be force-ended")
	}
	l := gmAcquire(t, m)
	if p := gmFakePluginFromLease(t, l); p.Label() != "g2" {
		t.Fatalf("label = %q, want g2", p.Label())
	}
	l.Release()

	if err := m.Close(); err != nil {
		t.Fatal(err)
	}
	bNew.WaitShutdown(t)
}

// TestGenerationManager_CurrentCrashNoResurrection verifies that a crash of
// the current generation marks it unavailable, Acquire fails, and no older
// generation is promoted.
func TestGenerationManager_CurrentCrashNoResurrection(t *testing.T) {
	m, r := gmNewFakeManager(t, time.Second, nil)

	g1 := gmPublish(t, m, gmPrepare(t, m))
	lease := gmAcquire(t, m)
	b1 := r.at(0)

	b1.Crash()
	gmWaitFor(t, 2*time.Second, func() bool {
		return m.Current().g.stateGet() == genCrashed
	}, "current generation marked crashed")
	b1.WaitShutdown(t)

	if _, err := m.Acquire(context.Background()); !errors.Is(err, ErrGenerationUnavailable) {
		t.Fatalf("Acquire after crash err = %v, want ErrGenerationUnavailable", err)
	}
	if cur := m.Current(); cur == nil || cur.ID() != g1.ID() {
		t.Fatalf("current = %v, want crashed generation %d (no rollback)", cur, g1.ID())
	}

	// The outstanding lease release remains safe.
	lease.Release()

	if err := m.Close(); err != nil {
		t.Fatal(err)
	}
}

// TestGenerationManager_OldGenerationCrashIsolation verifies that a crash of
// a draining old generation only tears down that generation: the new current
// generation stays healthy and servable.
func TestGenerationManager_OldGenerationCrashIsolation(t *testing.T) {
	m, r := gmNewFakeManager(t, 5*time.Second, nil)

	g1 := gmPublish(t, m, gmPrepare(t, m))
	leaseOld := gmAcquire(t, m)
	pOld := gmFakePluginFromLease(t, leaseOld)
	blockErr := gmBlockAsync(pOld)
	bOld := r.at(0)
	bOld.WaitBlockEntered(t)

	g2 := gmPublish(t, m, gmPrepare(t, m))
	bNew := r.at(1)

	// Crash the old draining generation while its call is blocked.
	bOld.Crash()
	select {
	case err := <-blockErr:
		if err == nil {
			t.Fatal("old blocked call should fail when old generation crashes")
		}
	case <-time.After(2 * time.Second):
		t.Fatal("old blocked call did not return after crash")
	}
	bOld.WaitShutdown(t)

	// The new generation's health, backend and connections are untouched.
	if bNew.shutdownCalls.Load() != 0 {
		t.Fatal("new generation was shut down when old generation crashed")
	}
	l, err := m.Acquire(context.Background())
	if err != nil {
		t.Fatalf("new generation should remain available: %v", err)
	}
	if p := gmFakePluginFromLease(t, l); p.Label() != "g2" || l.GenerationID() != g2.ID() {
		t.Fatalf("new lease wrong generation: label=%s id=%d", p.Label(), l.GenerationID())
	}
	l.Release()

	leaseOld.Release()

	if err := m.Close(); err != nil {
		t.Fatal(err)
	}
	bNew.WaitShutdown(t)
	_ = g1
}

// TestGenerationManager_CloseDuringPrepare verifies Close cancels a candidate
// stuck in a readiness phase, cleans it up, unblocks Prepare, and rejects
// later operations.
func TestGenerationManager_CloseDuringPrepare(t *testing.T) {
	m := newGMTestManagerQuiet(t, time.Second)

	b := newGMFakeBackend("stuck")
	b.startBarrier = make(chan struct{}) // never closed; Start also selects ctx/ended
	m.newBackend = func(_ context.Context, _ uint64, _ func(context.Context, uint64) (*Client, error)) (genBackend, error) {
		return b, nil
	}

	prepErr := make(chan error, 1)
	go func() {
		_, err := m.Prepare(context.Background(), gmDummyFactory)
		prepErr <- err
	}()

	gmWaitFor(t, 2*time.Second, b.startStarted.Load, "stuck candidate entered Start")

	closeDone := make(chan struct{})
	go func() {
		_ = m.Close()
		close(closeDone)
	}()

	select {
	case <-closeDone:
	case <-time.After(5 * time.Second):
		t.Fatal("Close did not return while a candidate was preparing")
	}

	select {
	case err := <-prepErr:
		if err == nil {
			t.Fatal("Prepare should fail after Close")
		}
	case <-time.After(2 * time.Second):
		t.Fatal("Prepare did not return after Close")
	}

	if b.shutdownCalls.Load() != 1 {
		t.Fatalf("stuck candidate shutdown calls = %d, want 1", b.shutdownCalls.Load())
	}

	if _, err := m.Acquire(context.Background()); !errors.Is(err, ErrGenerationClosed) {
		t.Fatalf("Acquire after Close err = %v, want ErrGenerationClosed", err)
	}
	if _, err := m.Prepare(context.Background(), gmDummyFactory); !errors.Is(err, ErrGenerationClosed) {
		t.Fatalf("Prepare after Close err = %v, want ErrGenerationClosed", err)
	}
	// Close is idempotent.
	if err := m.Close(); err != nil {
		t.Fatalf("second Close: %v", err)
	}
}

// TestGenerationManager_CloseDrainsActiveLease verifies Close applies the
// drain rule: it waits for the in-flight call and lease to finish, then
// returns after cleanup.
func TestGenerationManager_CloseDrainsActiveLease(t *testing.T) {
	m, r := gmNewFakeManager(t, 30*time.Second, nil)

	g1 := gmPublish(t, m, gmPrepare(t, m))
	lease := gmAcquire(t, m)
	p := gmFakePluginFromLease(t, lease)
	blockErr := gmBlockAsync(p)
	b := r.at(0)
	b.WaitBlockEntered(t)

	closeDone := make(chan struct{})
	go func() {
		_ = m.Close()
		close(closeDone)
	}()

	// With a long drain timeout and an outstanding lease, Close must wait.
	select {
	case <-closeDone:
		t.Fatal("Close returned before the active lease was released")
	case <-time.After(200 * time.Millisecond):
	}

	// Business call completes via the barrier, then the lease is released.
	b.ReleaseBlock()
	select {
	case err := <-blockErr:
		if err != nil {
			t.Fatalf("blocked call error = %v", err)
		}
	case <-time.After(2 * time.Second):
		t.Fatal("blocked call did not complete after barrier release")
	}
	lease.Release()

	select {
	case <-closeDone:
	case <-time.After(5 * time.Second):
		t.Fatal("Close did not finish after lease release")
	}
	b.WaitShutdown(t)
	_ = g1
}

// TestGenerationManager_CloseDrainTimeout verifies Close bounded by the drain
// timeout force-ends generations with unreleased leases and still returns.
func TestGenerationManager_CloseDrainTimeout(t *testing.T) {
	m, r := gmNewFakeManager(t, 80*time.Millisecond, nil)

	g1 := gmPublish(t, m, gmPrepare(t, m))
	lease := gmAcquire(t, m)
	p := gmFakePluginFromLease(t, lease)
	blockErr := gmBlockAsync(p)
	b := r.at(0)
	b.WaitBlockEntered(t)

	closeDone := make(chan struct{})
	go func() {
		_ = m.Close()
		close(closeDone)
	}()

	select {
	case <-closeDone:
	case <-time.After(5 * time.Second):
		t.Fatal("Close did not return after drain timeout")
	}

	b.WaitShutdown(t)
	select {
	case err := <-blockErr:
		if err == nil {
			t.Fatal("blocked call should fail when Close force-ends the generation")
		}
	case <-time.After(2 * time.Second):
		t.Fatal("blocked call did not return after Close")
	}
	lease.Release()
	_ = g1
}

// newGMTestManagerQuiet builds a manager without the fake seam installed.
func newGMTestManagerQuiet(t *testing.T, drain time.Duration) *GenerationManager {
	t.Helper()
	m, err := NewGenerationManager(GenerationManagerConfig{
		PluginName:   "test-plugin",
		DrainTimeout: drain,
		Logger:       gmDiscardLogger(),
	})
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { _ = m.Close() })
	return m
}

// TestGenerationManager_CloseConcurrentPrepare hammers Prepare/Publish from
// many goroutines while Close runs, exercising the prepareWG registration
// serialization and the race detector. It must complete without a WaitGroup
// misuse, race report or leaked cleanup.
func TestGenerationManager_CloseConcurrentPrepare(t *testing.T) {
	m, _ := gmNewFakeManager(t, 100*time.Millisecond, nil)
	gmPublish(t, m, gmPrepare(t, m)) // seed a current generation

	var wg sync.WaitGroup
	for i := 0; i < 16; i++ {
		wg.Add(1)
		go func() {
			defer wg.Done()
			for j := 0; j < 50; j++ {
				c, err := m.Prepare(context.Background(), gmDummyFactory)
				if err != nil {
					return // manager closed (or test failure)
				}
				if _, err := m.Publish(c); err != nil {
					// Conflict or closed: Publish already destroyed c on the
					// conflict/closed paths; Destroy is an idempotent no-op
					// for consumed candidates.
					_ = c.Destroy()
				}
			}
		}()
	}

	time.Sleep(20 * time.Millisecond)
	if err := m.Close(); err != nil {
		t.Fatalf("Close: %v", err)
	}
	wg.Wait()

	if _, err := m.Prepare(context.Background(), gmDummyFactory); !errors.Is(err, ErrGenerationClosed) {
		t.Fatalf("Prepare after Close err = %v, want ErrGenerationClosed", err)
	}
	if err := m.Close(); err != nil {
		t.Fatalf("repeated Close: %v", err)
	}
}
