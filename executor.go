package gotaskflow

import (
	"cmp"
	"fmt"
	"io"
	"log"
	"runtime/debug"
	"slices"
	"sync"
	"sync/atomic"

	"github.com/noneback/go-taskflow/utils"
)

// Executor schedule and execute taskflow
type Executor interface {
	Wait()                     // Wait block until all tasks finished
	Profile(w io.Writer) error // Profile write flame graph raw text into w
	Trace(w io.Writer) error   // Trace write Chrome Trace Event data into w
	Run(tf *TaskFlow) Executor // Run start to schedule and execute taskflow
	// Start begins an independent run of tf and returns immediately. Multiple
	// runs of the same TaskFlow may overlap on one Executor; each run keeps
	// its own dependency counters, branch choices, failure state and
	// observations while sharing the executor's concurrency limit.
	Start(tf *TaskFlow) RunHandle
}

// RunHandle is the handle of one independent run started by Executor.Start.
type RunHandle interface {
	// Wait blocks until all work of this run has finished. Other runs of the
	// same Executor, including slower ones, do not block this call. It returns
	// a non-nil error if a task in this run panicked.
	Wait() error
	// Trace writes this run's own Chrome Trace Event data into w.
	Trace(w io.Writer) error
	// Profile writes this run's own flame graph raw text into w.
	Profile(w io.Writer) error
}

type innerExecutorImpl struct {
	concurrency uint
	pool        *utils.Copool

	enableProfiler bool
	enableTracer   bool

	legacyMu      sync.Mutex
	legacyProfile *profiler
	legacyTrace   *tracer
	legacyRuns    []*run
}

// NewExecutor returns an Executor with the specified concurrency and options.
// concurrency must be > 0. Recommend concurrency > runtime.NumCPU and MUST > num(subflows).
func NewExecutor(concurrency uint, opts ...Option) Executor {
	if concurrency == 0 {
		panic("executor concurrency cannot be zero")
	}
	e := &innerExecutorImpl{
		concurrency: concurrency,
	}
	for _, opt := range opts {
		opt(e)
	}
	e.pool = utils.NewCopool(e.concurrency)
	if e.enableProfiler {
		e.legacyProfile = newProfiler()
	}
	if e.enableTracer {
		e.legacyTrace = newTracer()
	}
	return e
}

// Start begins an independent run of tf and returns immediately.
func (e *innerExecutorImpl) Start(tf *TaskFlow) RunHandle {
	tf.frozen.Store(true)

	r := &run{
		e:    e,
		wq:   utils.NewQueue[*runNode](false),
		done: make(chan struct{}),
	}
	if e.enableProfiler {
		r.observer.profiler = newProfiler()
	}
	if e.enableTracer {
		r.observer.tracer = newTracer()
	}

	root := newRunGraph(r, tf.graph)
	root.setup()
	slices.SortFunc(root.entries, func(i, j *runNode) int {
		return cmp.Compare(i.def.priority, j.def.priority)
	})
	r.schedule(root.entries...)

	go func() {
		r.invokeGraph(root)
		r.wg.Wait()
		r.finish()
	}()

	e.legacyMu.Lock()
	e.legacyRuns = append(e.legacyRuns, r)
	e.legacyMu.Unlock()

	return &runHandle{r: r}
}

// Run start to schedule and execute taskflow. It preserves the original
// sequential behaviour: Run returns after the taskflow completes.
func (e *innerExecutorImpl) Run(tf *TaskFlow) Executor {
	_ = e.Start(tf).Wait()
	return e
}

// Wait: block until all tasks of all runs started through Run finished.
func (e *innerExecutorImpl) Wait() {
	e.legacyMu.Lock()
	runs := append([]*run(nil), e.legacyRuns...)
	e.legacyMu.Unlock()

	for _, r := range runs {
		<-r.done
	}
}

// Profile write flame graph raw text into w
func (e *innerExecutorImpl) Profile(w io.Writer) error {
	e.legacyMu.Lock()
	p := e.legacyProfile
	e.legacyMu.Unlock()
	if p == nil {
		return nil
	}
	return p.draw(w)
}

// Trace write Chrome Trace Event data into w
func (e *innerExecutorImpl) Trace(w io.Writer) error {
	e.legacyMu.Lock()
	t := e.legacyTrace
	e.legacyMu.Unlock()
	if t == nil {
		return nil
	}
	return t.draw(w)
}

type runHandle struct {
	r *run
}

func (h *runHandle) Wait() error {
	<-h.r.done
	h.r.mu.Lock()
	defer h.r.mu.Unlock()
	return h.r.firstErr
}

func (h *runHandle) Trace(w io.Writer) error {
	if h.r.observer.tracer == nil {
		return nil
	}
	return h.r.observer.tracer.draw(w)
}

func (h *runHandle) Profile(w io.Writer) error {
	if h.r.observer.profiler == nil {
		return nil
	}
	return h.r.observer.profiler.draw(w)
}

// run holds all mutable state of one execution of a definition graph.
type run struct {
	e *innerExecutorImpl

	mu       sync.Mutex
	wq       *utils.Queue[*runNode]
	wg       sync.WaitGroup
	canceled atomic.Bool
	firstErr error
	drained  bool
	graphs   []*runGraph

	observer observer
	done     chan struct{}
}

func (r *run) addGraph(g *runGraph) {
	r.mu.Lock()
	r.graphs = append(r.graphs, g)
	r.mu.Unlock()
}

// cancel stops dispatching further tasks of this run, records the first
// failure and releases still-queued work so Wait can observe all in-flight
// callbacks exiting. It never affects other runs.
func (r *run) cancel(err error) {
	r.mu.Lock()
	if r.firstErr == nil {
		r.firstErr = err
	}
	r.canceled.Store(true)
	if !r.drained {
		r.drained = true
		for {
			if _, ok := r.wq.TryPop(); !ok {
				break
			}
			r.wg.Done()
		}
	}
	graphs := append([]*runGraph(nil), r.graphs...)
	r.mu.Unlock()

	for _, g := range graphs {
		g.cond.L.Lock()
		g.cond.Broadcast()
		g.cond.L.Unlock()
	}
}

func (r *run) finish() {
	if r.e.enableProfiler && r.observer.profiler != nil {
		r.e.legacyMu.Lock()
		if r.e.legacyProfile != nil {
			r.e.legacyProfile.merge(r.observer.profiler)
		}
		r.e.legacyMu.Unlock()
	}
	if r.e.enableTracer && r.observer.tracer != nil {
		r.e.legacyMu.Lock()
		if r.e.legacyTrace != nil {
			r.e.legacyTrace.merge(r.observer.tracer)
		}
		r.e.legacyMu.Unlock()
	}
	close(r.done)
}

// runGraph is the per-run runtime state built from an immutable eGraph.
type runGraph struct {
	name        string
	r           *run
	parent      *span // span of the subflow that owns this graph, nil for root
	byDef       map[*innerNode]*runNode
	nodes       []*runNode
	entries     []*runNode
	joinCounter atomic.Int32
	cond        *sync.Cond
}

func newRunGraph(r *run, def *eGraph) *runGraph {
	g := &runGraph{
		name:  def.name,
		r:     r,
		byDef: make(map[*innerNode]*runNode, len(def.nodes)),
		nodes: make([]*runNode, 0, len(def.nodes)),
		cond:  sync.NewCond(&sync.Mutex{}),
	}
	for _, dn := range def.nodes {
		rn := &runNode{def: dn, g: g, mu: &sync.Mutex{}}
		g.nodes = append(g.nodes, rn)
		g.byDef[dn] = rn
	}
	r.addGraph(g)
	return g
}

func (g *runGraph) ref() {
	g.joinCounter.Add(1)
}

func (g *runGraph) deref() {
	g.cond.L.Lock()
	g.joinCounter.Add(-1)
	g.cond.Signal()
	g.cond.L.Unlock()
}

func (g *runGraph) recyclable() bool {
	return g.joinCounter.Load() == 0
}

func (g *runGraph) setup() {
	g.entries = g.entries[:0]
	for _, n := range g.nodes {
		n.mu.Lock()
		n.state.Store(kNodeStateIdle)
		n.joinCounter.Store(0)
		for _, dep := range n.def.dependents {
			if dep.Typ == nodeCondition {
				continue
			}
			n.joinCounter.Add(1)
		}
		n.mu.Unlock()
		if len(n.def.dependents) == 0 {
			g.entries = append(g.entries, n)
		}
	}
}

// runNode is the execution state of a node within one run.
type runNode struct {
	def         *innerNode
	g           *runGraph
	mu          *sync.Mutex
	state       atomic.Int32
	joinCounter atomic.Int32
}

func (n *runNode) recyclable() bool {
	return n.joinCounter.Load() == 0
}

func (n *runNode) drop() {
	for _, ds := range n.def.successors {
		if n.def.Typ == nodeCondition {
			continue
		}
		if succ := n.g.byDef[ds]; succ != nil {
			succ.joinCounter.Add(-1)
		}
	}
}

func (r *run) schedule(nodes ...*runNode) {
	for _, n := range nodes {
		r.mu.Lock()
		if r.canceled.Load() {
			r.mu.Unlock()
			continue
		}
		r.wg.Add(1)
		n.g.ref()
		r.wq.Put(n)
		r.mu.Unlock()

		n.g.cond.L.Lock()
		n.g.cond.Signal()
		n.g.cond.L.Unlock()
	}
}

func (r *run) invokeGraph(g *runGraph) bool {
	for {
		g.cond.L.Lock()
		r.mu.Lock()
		for !r.canceled.Load() && !g.recyclable() && r.wq.Len() == 0 {
			r.mu.Unlock()
			g.cond.Wait()
			r.mu.Lock()
		}
		if r.canceled.Load() || g.recyclable() {
			r.mu.Unlock()
			g.cond.L.Unlock()
			break
		}
		node := r.wq.Pop()
		r.mu.Unlock()
		g.cond.L.Unlock()

		// The shared work queue may hand us a node of a nested run graph;
		// resolve the span parent from the node's own graph so observations
		// keep pointing at this run's actual subflow relation.
		r.invokeNode(node, node.g.parent)
	}
	return !r.canceled.Load()
}

func (r *run) scheduleGraph(g *runGraph) bool {
	g.setup()
	slices.SortFunc(g.entries, func(i, j *runNode) int {
		return cmp.Compare(i.def.priority, j.def.priority)
	})
	r.schedule(g.entries...)
	ok := r.invokeGraph(g)
	g.cond.Signal()
	return ok
}

func (r *run) scheSuccessors(node *runNode) {
	candidates := make([]*runNode, 0, len(node.def.successors))
	for _, ds := range node.def.successors {
		n := node.g.byDef[ds]
		if n == nil {
			continue
		}
		n.mu.Lock()
		if n.recyclable() && n.state.Load() == kNodeStateIdle {
			n.state.Store(kNodeStateWaiting)
			candidates = append(candidates, n)
		}
		n.mu.Unlock()
	}
	slices.SortFunc(candidates, func(i, j *runNode) int {
		return cmp.Compare(i.def.priority, j.def.priority)
	})
	node.setup()
	r.schedule(candidates...)
}

func (n *runNode) setup() {
	n.mu.Lock()
	defer n.mu.Unlock()
	n.state.Store(kNodeStateIdle)
	n.joinCounter.Store(0)
	for _, dep := range n.def.dependents {
		if dep.Typ == nodeCondition {
			continue
		}
		n.joinCounter.Add(1)
	}
}

func (r *run) invokeNode(node *runNode, parentSpan *span) {
	switch p := node.def.ptr.(type) {
	case *Static:
		r.e.pool.Go(r.invokeStatic(node, parentSpan, p))
	case *Subflow:
		r.e.pool.Go(r.invokeSubflow(node, parentSpan, p))
	case *Condition:
		r.e.pool.Go(r.invokeCondition(node, parentSpan, p))
	default:
		panic("unsupported node")
	}
}

func (r *run) invokeStatic(node *runNode, parentSpan *span, p *Static) func() {
	return func() {
		s := r.observer.openSpan(node, parentSpan)
		defer func() {
			rec := recover()
			if rec != nil {
				r.fail(node, rec, "static")
			}
			r.observer.closeSpan(s, rec == nil)
			node.drop()
			// Schedule successors before releasing this node, so the graph
			// counter can never transiently reach zero while work remains.
			if rec == nil && !r.canceled.Load() {
				r.scheSuccessors(node)
			}
			node.g.deref()
			r.wg.Done()
		}()

		if r.canceled.Load() {
			return
		}
		node.state.Store(kNodeStateRunning)
		p.handle()
		node.state.Store(kNodeStateFinished)
	}
}

func (r *run) invokeSubflow(node *runNode, parentSpan *span, p *Subflow) func() {
	return func() {
		s := r.observer.openSpan(node, parentSpan)
		defer func() {
			rec := recover()
			if rec != nil {
				r.fail(node, rec, "subflow")
			}
			r.observer.closeSpan(s, rec == nil)

			if rec == nil && !r.canceled.Load() {
				// The definition was fully expanded by ensureInstantiated before
				// control got here, so this run always sees a complete subgraph.
				child := newRunGraph(r, p.g)
				child.parent = s
				r.scheduleGraph(child)
			}

			node.drop()
			if rec == nil && !r.canceled.Load() {
				r.scheSuccessors(node)
			}
			node.g.deref()
			r.wg.Done()
		}()

		if r.canceled.Load() {
			return
		}
		node.state.Store(kNodeStateRunning)
		p.ensureInstantiated()
		node.state.Store(kNodeStateFinished)
	}
}

func (r *run) invokeCondition(node *runNode, parentSpan *span, p *Condition) func() {
	return func() {
		s := r.observer.openSpan(node, parentSpan)
		defer func() {
			rec := recover()
			if rec != nil {
				r.fail(node, rec, "condition")
			}
			r.observer.closeSpan(s, rec == nil)
			node.drop()
			node.g.deref()
			r.wg.Done()
			node.setup()
		}()
		if r.canceled.Load() {
			return
		}
		node.state.Store(kNodeStateRunning)

		choice := p.handle()
		next, ok := p.mapper[choice]
		if !ok {
			panic(fmt.Sprintf("condition task %q failed: no successor for choice %d", node.def.name, choice))
		}
		node.state.Store(kNodeStateFinished)

		// A successor of a condition is not counted against the condition, so
		// in the common case its counter is already zero. If it has another
		// non-condition predecessor that has not finished yet, leave it idle:
		// the remaining predecessor will schedule it through scheSuccessors.
		if succ := node.g.byDef[next]; succ != nil {
			succ.mu.Lock()
			if succ.recyclable() && succ.state.Load() == kNodeStateIdle {
				succ.state.Store(kNodeStateWaiting)
				succ.mu.Unlock()
				r.schedule(succ)
			} else {
				succ.mu.Unlock()
			}
		}
	}
}

func (r *run) fail(node *runNode, rec interface{}, kind string) {
	err := fmt.Errorf("task %q panicked: %v", node.def.name, rec)
	log.Printf("[go-taskflow] graph %q canceled: %s task %q panicked: %v\n%s",
		node.g.name, kind, node.def.name, rec, debug.Stack())
	r.cancel(err)
}

// getDependentNames extracts predecessor task names from a node definition.
func getDependentNames(node *innerNode) []string {
	if len(node.dependents) == 0 {
		return nil
	}
	names := make([]string, len(node.dependents))
	for i, dep := range node.dependents {
		names[i] = dep.name
	}
	return names
}
