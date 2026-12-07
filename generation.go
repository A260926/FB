// Copyright IBM Corp. 2016, 2026
// SPDX-License-Identifier: MPL-2.0

package plugin

import (
	"context"
	"errors"
	"fmt"
	"sync"
	"sync/atomic"
	"time"

	hclog "github.com/hashicorp/go-hclog"
)

// Generation manager errors. Callers can use errors.Is to detect the
// condition without depending on the exact message.
var (
	// ErrGenerationConflict is returned by Publish when the candidate was
	// prepared against a generation that is no longer current because a
	// newer replacement was published first. The stale candidate is destroyed
	// (its plugin process is stopped) and must not be published again.
	ErrGenerationConflict = errors.New("generation candidate is stale: its base generation is no longer current")

	// ErrGenerationClosed is returned by Prepare, Publish and Acquire after
	// the GenerationManager has been closed.
	ErrGenerationClosed = errors.New("generation manager is closed")

	// ErrGenerationUnavailable is returned by Acquire when the current
	// generation is not servable, for example because its plugin process
	// crashed. The manager never resurrects an older generation on its own.
	ErrGenerationUnavailable = errors.New("current plugin generation is unavailable")

	// ErrGenerationNotFound is returned by AcquireGeneration when no
	// generation with the requested id is known.
	ErrGenerationNotFound = errors.New("plugin generation not found")

	// ErrReattachNotManaged is returned when a candidate client is configured
	// to reattach to an existing process. The manager only takes ownership
	// of Clients that start their own subprocess.
	ErrReattachNotManaged = errors.New("generation manager only manages clients started from Cmd or RunnerFunc, not Reattach")

	// ErrCandidateInvalid is returned when a Candidate is published more
	// than once or after it has been destroyed.
	ErrCandidateInvalid = errors.New("generation candidate is invalid or already consumed")
)

// defaultGenerationDrainTimeout is used when GenerationManagerConfig.DrainTimeout
// is zero. It bounds how long a retired generation is allowed to keep its
// process alive while outstanding leases drain before the process is forced
// to end.
const defaultGenerationDrainTimeout = 30 * time.Second

// GenerationManagerConfig configures a GenerationManager.
type GenerationManagerConfig struct {
	// PluginName is the plugin type (key into the candidate ClientConfig's
	// Plugins map) that every candidate must successfully Dispense during
	// the readiness gate before it may be published.
	PluginName string

	// DrainTimeout is the maximum time a retired generation waits for its
	// outstanding leases to be released before its plugin process is force
	// ended. If zero, DefaultGenerationDrainTimeout is used.
	DrainTimeout time.Duration

	// ReadyTimeout bounds the whole readiness sequence (handshake, RPC
	// client creation, Ping and the readiness Dispense) of a candidate.
	// If zero, the context passed to Prepare governs the wait; the per-client
	// ClientConfig.StartTimeout still bounds the protocol handshake.
	ReadyTimeout time.Duration

	// Logger is used for manager lifecycle logging. If nil, a default
	// hclog logger writing to the default output is used.
	Logger hclog.Logger
}

// GenerationManager orchestrates blue-green replacement of a long-running
// plugin served by one or more Client instances ("generations").
//
// The workflow is:
//
//  1. Prepare starts a fresh Client for a candidate executable and runs
//     the existing go-plugin handshake, Ping and a Dispense of PluginName.
//     Preparation (including the slow subprocess startup) runs without the
//     manager lock.
//  2. Publish atomically promotes the candidate. Publish uses optimistic
//     concurrency: the candidate records the generation that was current when
//     Prepare started; if a different generation is current at Publish
//     time the candidate is stale, Publish returns ErrGenerationConflict
//     and the candidate is destroyed.
//  3. Callers Acquire a Lease on the current generation. The lease carries
//     the dispensed plugin object and a repeatable Release function; the
//     lease must be held for the entire lifetime of the business call.
//  4. When a generation is replaced, it keeps serving the leases acquired
//     before the publish point. Its process is stopped only after the last
//     lease is released, or once DrainTimeout elapses (force end).
//  5. Close stops new Acquire/Publish calls, aborts and cleans up every
//     in-flight or prepared candidate, and drains every generation with the
//     same lease/drain rule. Close blocks until all cleanup has completed.
//
// The manager does not wrap or intercept methods on the dispensed plugin
// object and does not change the go-plugin RPC wire format: net/rpc and
// gRPC clients are driven exactly as if used directly.
//
// A GenerationManager only owns Clients created through Prepare's factory
// with Cmd or RunnerFunc set. Reattach clients are rejected.
type GenerationManager struct {
	cfg    GenerationManagerConfig
	logger hclog.Logger

	// closeCtx is canceled (and closeCh closed) by Close.
	closeCtx    context.Context
	closeCancel context.CancelFunc
	closeOnce   sync.Once
	closedDone  chan struct{}

	mu         sync.Mutex
	closed     bool
	nextID     uint64
	current    *generation
	gens       map[uint64]*generation
	candidates map[*Candidate]struct{}

	// prepareWG tracks in-flight Prepare calls so Close can wait for their
	// cleanup paths to finish.
	prepareWG sync.WaitGroup

	// bgWG tracks per-generation watcher and drain coordinator goroutines.
	bgWG sync.WaitGroup

	// newBackend is the seam used to construct the per-generation backend.
	// Production wiring uses newClientGenBackend; tests replace it with a
	// deterministic fake.
	newBackend func(ctx context.Context, id uint64, newClient func(context.Context, uint64) (*Client, error)) (genBackend, error)
}

// Generation is the public handle to a published generation.
type Generation struct {
	g *generation
}

// ID returns the manager-assigned, monotonically increasing generation id.
// The initial published generation has id 1.
func (g *Generation) ID() uint64 { return g.g.id }

// Candidate is a prepared replacement that has passed the readiness gate but
// has not yet been published. A Candidate is consumed exactly once by
// Publish or destroyed via Destroy (or by a failed/stale Publish).
type Candidate struct {
	m      *GenerationManager
	id     uint64
	baseID uint64

	g *generation

	destroyOnce sync.Once
	destroyed   bool
	published   bool
}

// ID returns the candidate's generation id.
func (c *Candidate) ID() uint64 { return c.id }

// BaseID returns the id of the generation that was current when Prepare
// started (0 when there was no current generation). Publish only succeeds
// while this is still the current generation.
func (c *Candidate) BaseID() uint64 { return c.baseID }

// Destroy discards a prepared candidate without publishing it and stops its
// plugin process. It is safe to call multiple times and after Publish
// (in which case it is a no-op).
func (c *Candidate) Destroy() error {
	c.destroy()
	return nil
}

// Lease represents an acquired call slot on a generation.
//
// The Plugin value is the object returned by Client.Dispense for the
// configured plugin name (for example a net/rpc or gRPC client
// implementation). The caller may invoke any method on it for the duration
// of the business call and must call Release when the call completes.
// Release is idempotent: calling it more than once has no additional effect.
//
// Release only returns the lease slot; the manager does not wrap or close
// the dispensed plugin object itself. Each Acquire dispenses a fresh plugin
// object over the generation's protocol connection, and all of a
// generation's connections, broker streams and the plugin process are reaped
// when that generation is shut down (after its leases drain or the drain
// deadline elapses).
type Lease struct {
	gen    *generation
	plugin interface{}
	once   sync.Once
}

// GenerationID returns the id of the generation this lease is bound to.
func (l *Lease) GenerationID() uint64 { return l.gen.id }

// Plugin returns the dispensed plugin object for the lease's generation.
func (l *Lease) Plugin() interface{} { return l.plugin }

// Release returns the lease to its generation. It is safe to call repeatedly;
// only the first call releases the underlying lease slot. When the last
// lease of a retired generation is released, that generation's process is
// shut down.
func (l *Lease) Release() {
	l.once.Do(func() { l.gen.releaseLease() })
}

// NewGenerationManager creates a GenerationManager with the given config.
// The manager does not start any plugin until Prepare is called.
func NewGenerationManager(cfg GenerationManagerConfig) (*GenerationManager, error) {
	if cfg.PluginName == "" {
		return nil, errors.New("GenerationManagerConfig.PluginName is required")
	}
	if cfg.DrainTimeout <= 0 {
		cfg.DrainTimeout = defaultGenerationDrainTimeout
	}
	logger := cfg.Logger
	if logger == nil {
		logger = hclog.New(&hclog.LoggerOptions{
			Name:   "generation-manager",
			Level:  hclog.Info,
			Output: hclog.DefaultOutput,
		})
	}

	closeCtx, closeCancel := context.WithCancel(context.Background())
	m := &GenerationManager{
		cfg:         cfg,
		logger:      logger.Named("genmgr"),
		closeCtx:    closeCtx,
		closeCancel: closeCancel,
		closedDone:  make(chan struct{}),
		gens:        make(map[uint64]*generation),
		candidates:  make(map[*Candidate]struct{}),
	}
	m.newBackend = func(ctx context.Context, id uint64, newClient func(context.Context, uint64) (*Client, error)) (genBackend, error) {
		client, err := newClient(ctx, id)
		if err != nil {
			return nil, err
		}
		if client == nil {
			return nil, fmt.Errorf("client factory returned nil client for generation %d", id)
		}
		if client.config == nil {
			return nil, fmt.Errorf("client for generation %d has no config", id)
		}
		if client.config.Reattach != nil {
			return nil, fmt.Errorf("%w: generation %d", ErrReattachNotManaged, id)
		}
		return &clientGenBackend{c: client}, nil
	}
	return m, nil
}

// Current returns the currently published generation, or nil if none has
// been published yet or the manager is closed.
func (m *GenerationManager) Current() *Generation {
	m.mu.Lock()
	defer m.mu.Unlock()
	if m.current == nil {
		return nil
	}
	return &Generation{g: m.current}
}

// Closed reports whether Close has been called.
func (m *GenerationManager) Closed() bool {
	m.mu.Lock()
	defer m.mu.Unlock()
	return m.closed
}

// Prepare starts a candidate replacement built by newClient and validates
// it through the existing protocol handshake, Ping and a Dispense of
// cfg.PluginName. The slow startup and readiness checks run without holding
// the manager lock.
//
// The candidate snapshots the current generation at preparation start for
// the optimistic publish comparison. If any readiness step fails, the
// candidate and its client are cleaned up and the error is returned; the
// current generation (if any) is unaffected and keeps serving.
//
// The returned Candidate is ready to Publish. The caller remains responsible
// for Publish or Candidate.Destroy; if the manager is closed before either,
// Close destroys the candidate.
func (m *GenerationManager) Prepare(ctx context.Context, newClient func(ctx context.Context, generationID uint64) (*Client, error)) (*Candidate, error) {
	if newClient == nil {
		return nil, errors.New("Prepare requires a non-nil client factory")
	}
	if ctx == nil {
		ctx = context.Background()
	}

	// Register with prepareWG while holding m.mu and after the closed check:
	// this pairs every positive Add with either a Prepare that Close will
	// wait for, or a rejected call that never Adds. It prevents an Add
	// racing Close's Wait.
	m.mu.Lock()
	if m.closed {
		m.mu.Unlock()
		return nil, ErrGenerationClosed
	}
	m.prepareWG.Add(1)
	defer m.prepareWG.Done()

	m.nextID++
	id := m.nextID
	baseID := uint64(0)
	if m.current != nil {
		baseID = m.current.id
	}
	cand := &Candidate{m: m, id: id, baseID: baseID}
	m.candidates[cand] = struct{}{}
	m.mu.Unlock()

	// Preparation is canceled both by the caller's context and by Close.
	prepCtx, cancelPrep := context.WithCancel(ctx)
	defer cancelPrep()
	stopCloseWatch := context.AfterFunc(m.closeCtx, cancelPrep)
	defer stopCloseWatch()

	if m.cfg.ReadyTimeout > 0 {
		var cancelReady context.CancelFunc
		prepCtx, cancelReady = context.WithTimeout(prepCtx, m.cfg.ReadyTimeout)
		defer cancelReady()
	}

	backend, err := m.newBackend(prepCtx, id, newClient)
	if err != nil {
		cand.destroy()
		return nil, fmt.Errorf("prepare generation %d: %w", id, err)
	}

	g := &generation{
		id:     id,
		m:      m,
		b:      backend,
		doneCh: make(chan struct{}),
		exitCh: make(chan struct{}),
	}
	g.state.Store(int32(genPrepared))
	cand.g = g

	if err := g.prepare(prepCtx, m.cfg.PluginName); err != nil {
		m.logger.Error("candidate failed readiness gate; cleaning up",
			"generation", id, "base", baseID, "error", err)
		cand.destroy()
		return nil, err
	}

	// The candidate process is live and healthy; watch it for unexpected
	// exits until it is published, destroyed, or closed.
	m.bgWG.Add(1)
	go g.watch()

	m.logger.Info("candidate ready", "generation", id, "base", baseID)
	return cand, nil
}

// Publish atomically promotes a prepared candidate to the current
// generation. If the generation current at Publish time differs from the
// candidate's base generation (because another replacement won the race),
// the candidate is destroyed and ErrGenerationConflict is returned.
//
// On success the previous current generation (if any) begins draining: it
// keeps serving leases acquired before the publish point and is shut down
// once its last lease is released or DrainTimeout elapses.
func (m *GenerationManager) Publish(cand *Candidate) (*Generation, error) {
	if cand == nil {
		return nil, errors.New("Publish requires a non-nil candidate")
	}
	if cand.m != m {
		return nil, errors.New("candidate was not created by this generation manager")
	}

	m.mu.Lock()
	if m.closed {
		m.mu.Unlock()
		cand.destroy()
		return nil, ErrGenerationClosed
	}
	if cand.published || cand.destroyed || cand.g == nil {
		m.mu.Unlock()
		return nil, ErrCandidateInvalid
	}

	currentID := uint64(0)
	var old *generation
	if m.current != nil {
		currentID = m.current.id
		old = m.current
	}

	if cand.baseID != currentID {
		m.mu.Unlock()
		cand.destroy()
		m.logger.Warn("rejecting stale candidate",
			"candidate", cand.id, "base", cand.baseID, "current", currentID)
		return nil, fmt.Errorf("%w: candidate %d was prepared against generation %d, current is %d",
			ErrGenerationConflict, cand.id, cand.baseID, currentID)
	}

	// A candidate that crashed while waiting to be published cannot be
	// promoted.
	if cand.g.stateGet() != genPrepared {
		m.mu.Unlock()
		cand.destroy()
		return nil, fmt.Errorf("%w: candidate %d is no longer healthy", ErrCandidateInvalid, cand.id)
	}

	cand.published = true
	delete(m.candidates, cand)
	g := cand.g
	g.state.Store(int32(genActive))
	m.current = g
	m.gens[g.id] = g
	m.mu.Unlock()

	if old != nil {
		old.beginDrain("replaced by generation " + fmt.Sprintf("%d", g.id))
	}
	m.logger.Info("generation published", "generation", g.id, "previous", currentID)
	return &Generation{g: g}, nil
}

// Acquire returns a lease on the current generation. The lease's Plugin is
// a freshly dispensed plugin object for GenerationManagerConfig.PluginName.
//
// After a successful Publish, new Acquire calls are routed to the new
// generation; leases handed out before the publish point remain bound to
// the previous generation until released.
//
// It returns ErrGenerationClosed after Close and ErrGenerationUnavailable
// when the current generation has crashed or is otherwise not active.
func (m *GenerationManager) Acquire(ctx context.Context) (*Lease, error) {
	m.mu.Lock()
	if m.closed {
		m.mu.Unlock()
		return nil, ErrGenerationClosed
	}
	g := m.current
	m.mu.Unlock()
	if g == nil {
		return nil, fmt.Errorf("%w: no generation has been published", ErrGenerationUnavailable)
	}
	return g.acquire(ctx, m.cfg.PluginName)
}

// AcquireGeneration returns a lease on a specific generation id. Only the
// currently active generation accepts new leases; retired generations are
// draining and existing leases on them continue to be served. This is useful
// for callers that want to pin/verify the generation they are about to use.
func (m *GenerationManager) AcquireGeneration(ctx context.Context, id uint64) (*Lease, error) {
	m.mu.Lock()
	if m.closed {
		m.mu.Unlock()
		return nil, ErrGenerationClosed
	}
	g := m.gens[id]
	m.mu.Unlock()
	if g == nil {
		if m.current != nil && m.current.id == id {
			g = m.current
		} else {
			return nil, fmt.Errorf("%w: %d", ErrGenerationNotFound, id)
		}
	}
	return g.acquire(ctx, m.cfg.PluginName)
}

// Close shuts the manager down. It:
//
//   - marks the manager closed so new Prepare/Publish/Acquire calls fail;
//   - cancels and cleans up every candidate still being prepared or held
//     unpublished (their clients are killed);
//   - ends every published generation using the same drain rule as a
//     replacement: wait for outstanding leases up to DrainTimeout, then
//     force-end the process;
//   - waits for all cleanup goroutines and process reaping to finish.
//
// Close is idempotent and blocks until the first Close's cleanup completes;
// concurrent and repeated calls return after cleanup is done.
func (m *GenerationManager) Close() error {
	m.closeOnce.Do(func() {
		m.closeCancel()
		m.closeAndWait()
		close(m.closedDone)
	})
	<-m.closedDone
	return nil
}

func (m *GenerationManager) closeAndWait() {
	// Mark closed and snapshot everything that still needs handling.
	m.mu.Lock()
	m.closed = true
	cands := make([]*Candidate, 0, len(m.candidates))
	for c := range m.candidates {
		cands = append(cands, c)
	}
	gens := make([]*generation, 0, len(m.gens)+1)
	seen := make(map[*generation]struct{})
	for _, g := range m.gens {
		if _, ok := seen[g]; !ok {
			seen[g] = struct{}{}
			gens = append(gens, g)
		}
	}
	if m.current != nil {
		if _, ok := seen[m.current]; !ok {
			gens = append(gens, m.current)
		}
	}
	m.mu.Unlock()

	// Let in-flight Prepare calls observe the canceled close context and run
	// their own failure cleanup (which kills their client). Waiting first also
	// closes the window where a candidate's generation shell exists but its
	// backend has not been attached yet.
	m.prepareWG.Wait()

	// Destroy candidates that are still outstanding: fully prepared but never
	// published, or a Prepare that raced the close and finished successfully.
	// destroy is idempotent and a no-op for candidates already self-cleaned.
	for _, c := range cands {
		c.destroy()
	}

	// Apply the drain rule to every published generation, in parallel.
	var drainWG sync.WaitGroup
	for _, g := range gens {
		drainWG.Add(1)
		go func(g *generation) {
			defer drainWG.Done()
			g.beginDrain("manager closed")
			<-g.doneCh
		}(g)
	}
	drainWG.Wait()

	// Wait for watcher/drain-coordinator goroutines to exit.
	m.bgWG.Wait()

	m.mu.Lock()
	m.current = nil
	m.gens = make(map[uint64]*generation)
	m.candidates = make(map[*Candidate]struct{})
	m.mu.Unlock()

	m.logger.Info("generation manager closed")
}

// destroy stops the candidate's generation backend exactly once and removes
// it from the manager's candidate set. A candidate that was already published
// owns a generation managed by the manager's drain/close lifecycle, so destroy
// does not stop it.
func (c *Candidate) destroy() {
	c.destroyOnce.Do(func() {
		var genToShutdown *generation
		if c.m != nil {
			c.m.mu.Lock()
			c.destroyed = true
			delete(c.m.candidates, c)
			if !c.published && c.g != nil {
				genToShutdown = c.g
			}
			c.m.mu.Unlock()
		} else if c.g != nil && !c.published {
			genToShutdown = c.g
		}
		if genToShutdown != nil {
			genToShutdown.shutdown()
		}
	})
}

// genState is the lifecycle state of a generation.
type genState int32

const (
	// genPrepared: passed the gate, not yet published.
	genPrepared genState = iota
	// genActive: the current generation serving new Acquire calls.
	genActive
	// genDraining: replaced or closing; only existing leases continue.
	genDraining
	// genCrashed: its process exited unexpectedly.
	genCrashed
	// genClosed: fully shut down and reaped.
	genClosed
)

// generation is one plugin process generation and its lease accounting.
type generation struct {
	id uint64
	m  *GenerationManager
	b  genBackend

	state atomic.Int32 // genState

	// mu guards leases and the non-atomic state transitions that need to
	// coordinate with acquire. The state atomic is used for lock-free reads;
	// transitions that must serialize with acquire use mu.
	mu     sync.Mutex
	leases int

	// leaseWG tracks outstanding leases. Add is called while holding mu and
	// only while state is genActive; Wait is used by a drain coordinator
	// after the generation has transitioned to genDraining.
	leaseWG sync.WaitGroup

	drainOnce    sync.Once
	shutdownOnce sync.Once

	// doneCh is closed once shutdown has fully run (backend reaped).
	doneCh chan struct{}
	// exitCh is closed by the crash watcher when the backend process exits.
	exitCh   chan struct{}
	exitOnce sync.Once
}

func (g *generation) stateGet() genState { return genState(g.state.Load()) }

// acquire dispenses a plugin object and accounts for a lease.
func (g *generation) acquire(ctx context.Context, pluginName string) (*Lease, error) {
	g.mu.Lock()
	st := g.stateGet()
	if st != genActive {
		g.mu.Unlock()
		switch st {
		case genCrashed:
			return nil, fmt.Errorf("%w: generation %d process exited", ErrGenerationUnavailable, g.id)
		case genPrepared:
			return nil, fmt.Errorf("%w: generation %d is not published", ErrGenerationUnavailable, g.id)
		default:
			return nil, fmt.Errorf("%w: generation %d is draining", ErrGenerationUnavailable, g.id)
		}
	}
	g.leases++
	g.leaseWG.Add(1)
	g.mu.Unlock()

	obj, err := callWithContext(ctx, func() (interface{}, error) {
		return g.b.Dispense(ctx, pluginName)
	})
	if err != nil {
		// Roll back the lease slot so accounting stays consistent.
		g.mu.Lock()
		g.leases--
		g.mu.Unlock()
		g.leaseWG.Done()
		return nil, fmt.Errorf("acquire plugin %q from generation %d: %w", pluginName, g.id, err)
	}

	return &Lease{gen: g, plugin: obj}, nil
}

func (g *generation) releaseLease() {
	g.mu.Lock()
	if g.leases > 0 {
		g.leases--
	}
	g.mu.Unlock()
	g.leaseWG.Done()
}

// prepare runs the readiness gate sequence against the backend.
func (g *generation) prepare(ctx context.Context, pluginName string) error {
	if err := callWithContextErr(ctx, g.b.Start); err != nil {
		return fmt.Errorf("protocol handshake failed: %w", err)
	}
	if err := callWithContextErr(ctx, g.b.Connect); err != nil {
		return fmt.Errorf("create RPC client failed: %w", err)
	}
	if err := callWithContextErr(ctx, g.b.Ping); err != nil {
		return fmt.Errorf("ping failed: %w", err)
	}
	if _, err := callWithContext(ctx, func() (interface{}, error) {
		return g.b.Dispense(ctx, pluginName)
	}); err != nil {
		return fmt.Errorf("dispense %q failed: %w", pluginName, err)
	}
	return nil
}

// watch waits for the backend process to exit and records a crash when the
// generation was active or prepared. It also reaps the backend.
func (g *generation) watch() {
	defer g.m.bgWG.Done()

	select {
	case <-g.b.Done():
		g.exitOnce.Do(func() { close(g.exitCh) })

		// Classify the exit as a crash only when the generation was still
		// accepting new leases (active) or waiting to be published
		// (prepared). An exit while draining or shutting down is the
		// expected consequence of replacement/Close.
		g.mu.Lock()
		prev := genState(g.state.Load())
		crashed := prev == genActive || prev == genPrepared
		if crashed {
			g.state.Store(int32(genCrashed))
		}
		g.mu.Unlock()

		if crashed {
			g.logger().Error("plugin generation process exited unexpectedly",
				"generation", g.id, "previous_state", prev)
		} else {
			g.logger().Debug("plugin generation exited during drain/shutdown",
				"generation", g.id, "state", prev)
		}
		g.shutdown()
	case <-g.doneCh:
		// Shutdown completed first.
	}
}

func (g *generation) logger() hclog.Logger {
	if g.m != nil && g.m.logger != nil {
		return g.m.logger.Named(fmt.Sprintf("gen-%d", g.id))
	}
	return hclog.NewNullLogger()
}

// beginDrain transitions an active generation to draining and starts the
// drain coordinator exactly once. It is a no-op for generations that are
// not active (already draining, crashed, prepared-but-unpublished, closed).
func (g *generation) beginDrain(reason string) {
	g.drainOnce.Do(func() {
		g.mu.Lock()
		st := g.stateGet()
		if st != genActive {
			g.mu.Unlock()
			return
		}
		g.state.Store(int32(genDraining))
		leases := g.leases
		timeout := g.m.cfg.DrainTimeout
		g.mu.Unlock()

		g.logger().Info("generation retiring; draining leases",
			"generation", g.id, "reason", reason, "outstanding_leases", leases,
			"drain_timeout", timeout)

		g.m.bgWG.Add(1)
		go g.drainCoordinator(timeout)
	})
}

// drainCoordinator waits for all leases to be released or the drain deadline
// (or an early process exit), then shuts the backend down.
func (g *generation) drainCoordinator(timeout time.Duration) {
	defer g.m.bgWG.Done()

	drained := make(chan struct{})
	go func() {
		g.leaseWG.Wait()
		close(drained)
	}()

	timer := time.NewTimer(timeout)
	defer timer.Stop()

	select {
	case <-drained:
		g.logger().Debug("all leases released; stopping generation", "generation", g.id)
	case <-timer.C:
		g.logger().Warn("drain deadline reached; force ending generation",
			"generation", g.id, "drain_timeout", timeout)
	case <-g.exitCh:
		g.logger().Warn("generation process exited before drain completed; reaping",
			"generation", g.id)
	}

	g.shutdown()
}

// shutdown stops the backend exactly once and marks the generation closed.
// It blocks until the backend has been reaped (for the real Client this
// means Client.Kill has waited for the process and management goroutines).
func (g *generation) shutdown() {
	g.shutdownOnce.Do(func() {
		defer close(g.doneCh)

		g.b.Shutdown()

		// Preserve genCrashed so Acquire callers keep seeing the failure;
		// any other terminal state becomes genClosed.
		if g.stateGet() != genCrashed {
			g.state.Store(int32(genClosed))
		}

		if g.m != nil {
			g.m.mu.Lock()
			delete(g.m.gens, g.id)
			g.m.mu.Unlock()
		}
		g.logger().Debug("generation stopped", "generation", g.id)
	})
}

// genBackend is the lifecycle surface of one plugin generation. *Client is
// adapted by clientGenBackend; tests provide a deterministic fake.
type genBackend interface {
	// Start performs the subprocess launch and protocol handshake.
	Start(ctx context.Context) error
	// Connect creates the protocol client (net/rpc or gRPC) after Start.
	Connect(ctx context.Context) error
	// Ping verifies the protocol connection is alive.
	Ping(ctx context.Context) error
	// Dispense returns a plugin object for the named plugin.
	Dispense(ctx context.Context, name string) (interface{}, error)
	// Shutdown gracefully closes the protocol client and ensures the process
	// is killed and reaped. It must be safe to call once per generation.
	Shutdown()
	// Done returns a channel closed when the plugin process has exited.
	Done() <-chan struct{}
}

// clientGenBackend adapts *Client to genBackend.
type clientGenBackend struct {
	c  *Client
	cp ClientProtocol
}

func (b *clientGenBackend) Start(context.Context) error {
	_, err := b.c.Start()
	return err
}

func (b *clientGenBackend) Connect(context.Context) error {
	cp, err := b.c.Client()
	if err != nil {
		return err
	}
	b.cp = cp
	return nil
}

func (b *clientGenBackend) Ping(context.Context) error {
	if b.cp == nil {
		return errors.New("protocol client not connected")
	}
	return b.cp.Ping()
}

func (b *clientGenBackend) Dispense(_ context.Context, name string) (interface{}, error) {
	if b.cp == nil {
		return nil, errors.New("protocol client not connected")
	}
	return b.cp.Dispense(name)
}

func (b *clientGenBackend) Shutdown() {
	b.c.Kill()
}

func (b *clientGenBackend) Done() <-chan struct{} {
	if b.c.doneCtx == nil {
		// Defensive: a Client that never started has no done context.
		ch := make(chan struct{})
		close(ch)
		return ch
	}
	return b.c.doneCtx.Done()
}

// callWithContext runs fn and abandons its result if ctx is canceled or its
// deadline elapses. The underlying call may still be running; backend
// shutdown tears down its connections/process and unblocks it.
func callWithContext[T any](ctx context.Context, fn func() (T, error)) (T, error) {
	var zero T
	if ctx == nil {
		ctx = context.Background()
	}
	if err := ctx.Err(); err != nil {
		return zero, err
	}
	type result struct {
		val T
		err error
	}
	done := make(chan result, 1)
	go func() {
		v, err := fn()
		done <- result{val: v, err: err}
	}()
	select {
	case r := <-done:
		return r.val, r.err
	case <-ctx.Done():
		return zero, ctx.Err()
	}
}

func callWithContextErr(ctx context.Context, fn func(context.Context) error) error {
	_, err := callWithContext(ctx, func() (struct{}, error) {
		return struct{}{}, fn(ctx)
	})
	return err
}
