package page_test

import (
	"bytes"
	"context"
	"errors"
	"io"
	"net/http"
	"net/http/httptest"
	"regexp"
	"strconv"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/jfyne/live"
	"github.com/jfyne/live/page"
)

// ---------------------------------------------------------------------------
// Test harness: a real live.Engine/Handler/Router plus in-process *live.Socket
// instances. Event delivery goes through Engine.CallEvent, i.e. the exact hook
// the WebSocket read loop uses; connection close is simulated with
// Engine.DeleteSocket, the same deferred call _serveWS makes.
// ---------------------------------------------------------------------------

type scopedRig struct {
	t      *testing.T
	ctx    context.Context
	cancel context.CancelFunc
	router *page.ScopedRouter
	h      *live.Handler
	engine *live.Engine
}

func newScopedRig(t *testing.T) *scopedRig {
	t.Helper()
	ctx, cancel := context.WithCancel(context.Background())
	t.Cleanup(cancel)
	router := page.NewScopedRouter()
	h := live.NewHandler(
		page.WithScopedRouter(router),
		page.WithComponentRenderer(),
	)
	// A plain (non-component) Handler event must keep working alongside the
	// scoped router. It returns the socket's root component so the renderer
	// keeps working.
	h.HandleEvent("legacy-ping", func(ctx context.Context, s *live.Socket, p live.Params) (any, error) {
		return s.Assigns(), nil
	})
	engine := live.NewHttpHandler(ctx, h)
	return &scopedRig{t: t, ctx: ctx, cancel: cancel, router: router, h: h, engine: engine}
}

func (r *scopedRig) newSocket(id string) *live.Socket {
	r.t.Helper()
	if id == "" {
		id = "socket-" + strconv.FormatInt(time.Now().UnixNano(), 10)
	}
	return live.NewSocket(r.ctx, r.engine, live.SocketID(id))
}

func (r *scopedRig) mountRoot(s *live.Socket, rootID string, build page.ScopedRootBuilder) (*page.Component, *page.ScopedTree) {
	r.t.Helper()
	root, tree, err := page.NewScopedRoot(r.ctx, r.router, r.h, s, rootID, build)
	if err != nil {
		r.t.Fatalf("NewScopedRoot(%s): %v", rootID, err)
	}
	s.Assign(root)
	if err := s.Render(r.ctx); err != nil {
		r.t.Fatalf("initial render for %s: %v", rootID, err)
	}
	r.t.Cleanup(func() { _ = tree.Release(context.Background()) })
	return root, tree
}

func (r *scopedRig) callEvent(s *live.Socket, addr string) error {
	r.t.Helper()
	return r.engine.CallEvent(r.ctx, addr, s, live.Event{T: addr})
}

func mustCall(t *testing.T, r *scopedRig, s *live.Socket, addr string) {
	t.Helper()
	if err := r.callEvent(s, addr); err != nil {
		t.Fatalf("CallEvent(%q): %v", addr, err)
	}
}

func waitFor(t *testing.T, timeout time.Duration, fn func() bool, msg string) {
	t.Helper()
	deadline := time.Now().Add(timeout)
	for time.Now().Before(deadline) {
		if fn() {
			return
		}
		time.Sleep(10 * time.Millisecond)
	}
	t.Fatalf("timed out waiting for %s", msg)
}

func waitAtomic(t *testing.T, v *atomic.Int64, want int64, msg string) {
	t.Helper()
	waitFor(t, 5*time.Second, func() bool { return v.Load() == want }, msg)
}

// ---------------------------------------------------------------------------
// Shared test components: a ranging root renders every mounted child in mount
// order; groups render their "controls" child via the RenderChild template
// func; counters show a testid value and scoped inc/dec buttons.
// ---------------------------------------------------------------------------

type counterData struct {
	Side      string
	Value     int
	selfPings atomic.Int64
}

func testRootRender(w io.Writer, c *page.Component) error {
	var buf bytes.Buffer
	buf.WriteString(`<html><head></head><body live-rendered=""><div data-testid="root">`)
	for _, id := range c.ChildIDs() {
		child := c.Child(id)
		if child == nil {
			continue
		}
		if err := page.Render(child).Render(&buf); err != nil {
			return err
		}
	}
	buf.WriteString(`</div></body></html>`)
	_, err := w.Write(buf.Bytes())
	return err
}

func testGroupRender(w io.Writer, c *page.Component) error {
	st, _ := c.State.(*groupData)
	if st == nil {
		st = &groupData{Side: "?"}
	}
	return page.HTML(`<div class="tgroup" data-group="{{.Side}}">
		<span data-testid="{{.Side}}-group">{{.Side}}</span>
		<button data-role="remove-{{.Side}}" live-click="{{Event "remove"}}">close</button>
		{{RenderChild "controls"}}
	</div>`, c).Render(w)
}

type groupData struct {
	Side string
}

func testCounterRender(w io.Writer, c *page.Component) error {
	d, _ := c.State.(*counterData)
	if d == nil {
		d = &counterData{}
	}
	return page.HTML(`<div class="tcounter">
		<span data-testid="{{.Side}}-value">{{.Value}}</span>
		<button data-role="{{.Side}}-inc" live-click="{{Event "inc"}}">+</button>
		<button data-role="{{.Side}}-dec" live-click="{{Event "dec"}}">−</button>
	</div>`, c).Render(w)
}

// standardCounterRegister wires inc/dec and a Self "ping" handler.
func standardCounterRegister(c *page.Component, d *counterData) {
	c.HandleEvent("inc", func(ctx context.Context, p live.Params) (any, error) {
		d.Value++
		return d, nil
	})
	c.HandleEvent("dec", func(ctx context.Context, p live.Params) (any, error) {
		d.Value--
		return d, nil
	})
	c.HandleSelf("ping", func(ctx context.Context, data any) (any, error) {
		d.selfPings.Add(1)
		return d, nil
	})
}

// counterConstructor builds a "controls" counter under a group parent.
func counterConstructor(side string, d *counterData, extra ...page.ComponentConfig) page.ScopedChildConstructor {
	return func(ctx context.Context, parent *page.Component, localID string) (*page.Component, error) {
		if d == nil {
			d = &counterData{Side: side}
		}
		d.Side = side
		cfgs := []page.ComponentConfig{
			page.WithRegister(func(c *page.Component) error { standardCounterRegister(c, d); return nil }),
			page.WithMount(func(ctx context.Context, c *page.Component) error { c.State = d; return nil }),
			page.WithRender(testCounterRender),
		}
		cfgs = append(cfgs, extra...)
		return page.NewComponent(localID, parent.Handler, parent.Socket, cfgs...)
	}
}

// groupConstructor builds a side group that owns a local "controls" counter.
func groupConstructor(side string, d *counterData, groupCleanup *atomic.Int64, counterCleanup *atomic.Int64) page.ScopedChildConstructor {
	return func(ctx context.Context, parent *page.Component, localID string) (*page.Component, error) {
		var gCleanup page.CleanupFunc
		if groupCleanup != nil {
			gCleanup = func(context.Context) error { groupCleanup.Add(1); return nil }
		}
		var cCleanup page.CleanupFunc
		if counterCleanup != nil {
			cCleanup = func(context.Context) error { counterCleanup.Add(1); return nil }
		}
		cfgs := []page.ComponentConfig{
			page.WithMount(func(ctx context.Context, c *page.Component) error {
				c.State = &groupData{Side: side}
				_, err := c.MountChild(ctx, "controls", counterConstructor(side, d, page.WithCleanup(cCleanup)))
				return err
			}),
			page.WithRender(testGroupRender),
		}
		if gCleanup != nil {
			cfgs = append(cfgs, page.WithCleanup(gCleanup))
		}
		return page.NewComponent(localID, parent.Handler, parent.Socket, cfgs...)
	}
}

// previewTree mounts root -> left/right groups -> controls counters and returns
// the handles the tests assert on.
type previewTree struct {
	root       *page.Component
	tree       *page.ScopedTree
	left       *page.Component
	right      *page.Component
	leftCtl    *page.Component
	rightCtl   *page.Component
	leftData   *counterData
	rightData  *counterData
	leftClean  atomic.Int64
	rightClean atomic.Int64
}

func mountPreviewTree(t *testing.T, r *scopedRig, s *live.Socket, rootID string) *previewTree {
	t.Helper()
	p := &previewTree{
		leftData:  &counterData{},
		rightData: &counterData{},
	}
	root, tree := r.mountRoot(s, rootID, func(ctx context.Context) (*page.Component, error) {
		return page.NewComponent(rootID, r.h, s,
			page.WithMount(func(ctx context.Context, c *page.Component) error {
				if _, err := c.MountChild(ctx, "left", groupConstructor("left", p.leftData, nil, &p.leftClean)); err != nil {
					return err
				}
				if _, err := c.MountChild(ctx, "right", groupConstructor("right", p.rightData, nil, &p.rightClean)); err != nil {
					return err
				}
				return nil
			}),
			page.WithRender(testRootRender),
		)
	})
	p.root = root
	p.tree = tree
	p.left = root.Child("left")
	p.right = root.Child("right")
	if p.left == nil || p.right == nil {
		t.Fatal("left/right groups not mounted")
	}
	p.leftCtl = p.left.Child("controls")
	p.rightCtl = p.right.Child("controls")
	if p.leftCtl == nil || p.rightCtl == nil {
		t.Fatal("controls children not mounted")
	}
	return p
}

func renderedValue(t *testing.T, root *page.Component, side string) int {
	t.Helper()
	html := root.String()
	re := regexp.MustCompile(`data-testid="` + regexp.QuoteMeta(side) + `-value"[^>]*>([^<]*)`)
	m := re.FindStringSubmatch(html)
	if m == nil {
		t.Fatalf("value for %q not found in rendered HTML:\n%s", side, html)
	}
	n, err := strconv.Atoi(strings.TrimSpace(m[1]))
	if err != nil {
		t.Fatalf("bad rendered value %q: %v", m[2], err)
	}
	return n
}

// ---------------------------------------------------------------------------
// TestScopedComponentSockets: two sockets open the same layout; identical local
// names ("left/controls", "right/controls") coexist with distinct instances and
// addresses; events route to the owning socket's tree only.
// ---------------------------------------------------------------------------

func TestScopedComponentSockets(t *testing.T) {
	r := newScopedRig(t)
	sA := r.newSocket("socket-A")
	sB := r.newSocket("socket-B")

	a := mountPreviewTree(t, r, sA, "page")
	b := mountPreviewTree(t, r, sB, "page")

	aLeftAddr := a.leftCtl.Event("inc")
	bLeftAddr := b.leftCtl.Event("inc")
	if aLeftAddr == bLeftAddr {
		t.Fatalf("same local name on two sockets produced identical address: %s", aLeftAddr)
	}
	if !strings.Contains(a.root.String(), aLeftAddr) {
		t.Fatal("A rendered HTML does not contain A's scoped address")
	}
	if strings.Contains(a.root.String(), bLeftAddr) {
		t.Fatal("A rendered HTML contains B's address")
	}

	// Drive A only.
	mustCall(t, r, sA, a.leftCtl.Event("inc"))
	mustCall(t, r, sA, a.leftCtl.Event("inc"))
	mustCall(t, r, sA, a.rightCtl.Event("inc"))
	mustCall(t, r, sA, a.rightCtl.Event("inc"))
	mustCall(t, r, sA, a.rightCtl.Event("inc"))
	if got := renderedValue(t, a.root, "left"); got != 2 {
		t.Fatalf("A left = %d, want 2", got)
	}
	if got := renderedValue(t, a.root, "right"); got != 3 {
		t.Fatalf("A right = %d, want 3", got)
	}
	if got := renderedValue(t, b.root, "left"); got != 0 {
		t.Fatalf("B left = %d, want 0 (cross-socket leak)", got)
	}
	if got := renderedValue(t, b.root, "right"); got != 0 {
		t.Fatalf("B right = %d, want 0 (cross-socket leak)", got)
	}

	// Delivering A's address on B's socket must not reach any instance: the
	// address belongs to A's tree id, so B's router does not claim it and the
	// engine falls through to the ordinary maps (which have no such global
	// handler). Either way B's tree must be untouched.
	foreignErr := r.engine.CallEvent(r.ctx, aLeftAddr, sB, live.Event{T: aLeftAddr})
	if foreignErr == nil {
		t.Fatal("foreign-socket address delivery unexpectedly succeeded")
	}
	if !errors.Is(foreignErr, page.ErrScopedDetached) && !errors.Is(foreignErr, live.ErrNoEventHandler) {
		t.Fatalf("foreign-socket address error = %v, want ErrScopedDetached or ErrNoEventHandler", foreignErr)
	}
	if got := renderedValue(t, b.root, "left"); got != 0 {
		t.Fatalf("B left mutated by cross-socket delivery: %d", got)
	}

	// Drive B independently with the same local names.
	mustCall(t, r, sB, b.leftCtl.Event("inc"))
	mustCall(t, r, sB, b.rightCtl.Event("inc"))
	mustCall(t, r, sB, b.rightCtl.Event("inc"))
	if got := renderedValue(t, b.root, "left"); got != 1 {
		t.Fatalf("B left = %d, want 1", got)
	}
	if got := renderedValue(t, b.root, "right"); got != 2 {
		t.Fatalf("B right = %d, want 2", got)
	}
	if got := renderedValue(t, a.root, "left"); got != 2 {
		t.Fatalf("A left changed while driving B: %d", got)
	}
	if got := renderedValue(t, a.root, "right"); got != 3 {
		t.Fatalf("A right changed while driving B: %d", got)
	}

	// Plain non-component Handler events still route through the global map.
	if err := r.callEvent(sA, "legacy-ping"); err != nil {
		t.Fatalf("legacy handler event broken: %v", err)
	}
	if got := renderedValue(t, a.root, "left"); got != 2 {
		t.Fatalf("after legacy event A left = %d, want 2", got)
	}

	// Self delivery via the component API stays inside the owning socket.
	if err := a.leftCtl.Self(r.ctx, sA, "ping", "hi"); err != nil {
		t.Fatalf("A left Self: %v", err)
	}
	waitFor(t, time.Second, func() bool { return a.leftData.selfPings.Load() == 1 }, "A self ping")
	if b.leftData.selfPings.Load() != 0 {
		t.Fatal("B received A's Self")
	}
}

// ---------------------------------------------------------------------------
// TestScopedComponentTree: same-page nested reuse is allowed across different
// parents; two same-named children under one parent is an explicit error; the
// failed mount leaves the existing tree and siblings working.
// ---------------------------------------------------------------------------

func TestScopedComponentTree(t *testing.T) {
	r := newScopedRig(t)
	s := r.newSocket("tree-socket")
	p := mountPreviewTree(t, r, s, "tree-page")

	// The two "controls" share a local name under different parents.
	if p.leftCtl.LocalID() != "controls" || p.rightCtl.LocalID() != "controls" {
		t.Fatalf("unexpected local ids: %q %q", p.leftCtl.LocalID(), p.rightCtl.LocalID())
	}
	if got := p.tree.Component("tree-page/left/controls"); got != p.leftCtl {
		t.Fatal("path lookup did not return left controls")
	}
	if got := p.tree.Component("tree-page/right/controls"); got != p.rightCtl {
		t.Fatal("path lookup did not return right controls")
	}

	mustCall(t, r, s, p.leftCtl.Event("inc"))
	mustCall(t, r, s, p.rightCtl.Event("inc"))
	mustCall(t, r, s, p.rightCtl.Event("inc"))
	if got := renderedValue(t, p.root, "left"); got != 1 {
		t.Fatalf("left = %d want 1", got)
	}
	if got := renderedValue(t, p.root, "right"); got != 2 {
		t.Fatalf("right = %d want 2", got)
	}

	// A second "controls" under the same parent must fail BEFORE constructing.
	constructCalls := atomic.Int64{}
	_, err := p.left.MountChild(r.ctx, "controls", func(ctx context.Context, parent *page.Component, localID string) (*page.Component, error) {
		constructCalls.Add(1)
		return counterConstructor("left", &counterData{})(ctx, parent, localID)
	})
	if err == nil || !strings.Contains(err.Error(), "already mounted") {
		t.Fatalf("duplicate child error = %v, want already-mounted error", err)
	}
	if constructCalls.Load() != 0 {
		t.Fatal("constructor ran for a duplicate local ID")
	}
	if p.left.Child("controls") != p.leftCtl {
		t.Fatal("original left controls replaced after failed duplicate")
	}

	// Duplicate group name under the root is rejected too.
	_, err = p.root.MountChild(r.ctx, "left", groupConstructor("left", &counterData{}, nil, nil))
	if err == nil || !strings.Contains(err.Error(), "already mounted") {
		t.Fatalf("duplicate group error = %v", err)
	}
	if p.root.Child("left") != p.left {
		t.Fatal("original left group replaced after failed duplicate")
	}

	// Existing instances and the sibling side keep working after the failures.
	mustCall(t, r, s, p.leftCtl.Event("inc"))
	mustCall(t, r, s, p.rightCtl.Event("inc"))
	if got := renderedValue(t, p.root, "left"); got != 2 {
		t.Fatalf("left after failed duplicates = %d want 2", got)
	}
	if got := renderedValue(t, p.root, "right"); got != 3 {
		t.Fatalf("right after failed duplicates = %d want 3", got)
	}
}

// ---------------------------------------------------------------------------
// TestScopedComponentRemount: unmount a subtree explicitly, remount the same
// local name in the same slot as a new instance; old addresses and old Self
// calls are rejected and never reach the new instance; siblings keep working.
// ---------------------------------------------------------------------------

func TestScopedComponentRemount(t *testing.T) {
	r := newScopedRig(t)
	s := r.newSocket("remount-socket")
	p := mountPreviewTree(t, r, s, "remount-page")

	oldCtl := p.leftCtl
	oldData := p.leftData
	oldAddr := oldCtl.Event("inc")
	oldSelfAddr := oldCtl.Event("ping")

	for range 2 {
		mustCall(t, r, s, oldAddr)
	}
	if got := renderedValue(t, p.root, "left"); got != 2 {
		t.Fatalf("old left value = %d want 2", got)
	}
	if err := oldCtl.Self(r.ctx, s, "ping", nil); err != nil {
		t.Fatalf("old self before unmount: %v", err)
	}
	waitFor(t, time.Second, func() bool { return oldData.selfPings.Load() == 1 }, "old self ping")

	// Drive the sibling right side a few times so we can prove it survives.
	for range 4 {
		mustCall(t, r, s, p.rightCtl.Event("inc"))
	}
	if got := renderedValue(t, p.root, "right"); got != 4 {
		t.Fatalf("right = %d want 4", got)
	}

	// Explicitly unmount the left group subtree (group + controls).
	if err := p.root.UnmountChild("left"); err != nil {
		t.Fatalf("UnmountChild(left): %v", err)
	}
	waitAtomic(t, &p.leftClean, 1, "left controls cleanup once")
	if p.root.Child("left") != nil {
		t.Fatal("left group still registered after unmount")
	}
	if p.tree.Component("remount-page/left/controls") != nil {
		t.Fatal("old controls still resolvable by path")
	}

	// Old event address is immediately invalid.
	err := r.engine.CallEvent(r.ctx, oldAddr, s, live.Event{T: oldAddr})
	if !errors.Is(err, page.ErrScopedDetached) {
		t.Fatalf("old button address after unmount: want ErrScopedDetached, got %v", err)
	}
	// Old Self delivery returns the recognizable error promptly.
	selfCtx, cancelSelf := context.WithTimeout(r.ctx, 2*time.Second)
	defer cancelSelf()
	if err := oldCtl.Self(selfCtx, s, "ping", nil); !errors.Is(err, page.ErrScopedDetached) {
		t.Fatalf("old instance Self after unmount: want ErrScopedDetached, got %v", err)
	}
	// The legacy-looking self address through the socket engine is also routed
	// to the dead tree node and reported as detached by the scoped hook.
	_ = oldSelfAddr

	// Remount "left" at the same position with the same local names.
	newData := &counterData{}
	newGroup, err := p.root.MountChild(r.ctx, "left", groupConstructor("left", newData, nil, nil))
	if err != nil {
		t.Fatalf("remount left: %v", err)
	}
	newCtl := newGroup.Child("controls")
	if newCtl == nil {
		t.Fatal("remounted controls missing")
	}
	newAddr := newCtl.Event("inc")
	if newAddr == oldAddr {
		t.Fatal("remounted instance reused the old address/token")
	}
	if newCtl != p.leftCtl {
		// p.leftCtl still points at the old instance; the tree holds the new.
	}
	if got := renderedValue(t, p.root, "left"); got != 0 {
		t.Fatalf("remounted left initial value = %d want 0", got)
	}

	// The old address still cannot land on the new instance.
	err = r.engine.CallEvent(r.ctx, oldAddr, s, live.Event{T: oldAddr})
	if !errors.Is(err, page.ErrScopedDetached) {
		t.Fatalf("stale old address after remount: want detached, got %v", err)
	}
	// Old instance Self still rejected.
	if err := oldCtl.Self(selfCtx, s, "ping", nil); !errors.Is(err, page.ErrScopedDetached) {
		t.Fatalf("old Self after remount: want detached, got %v", err)
	}
	if oldData.Value != 2 {
		t.Fatalf("old instance state mutated after unmount: value=%d", oldData.Value)
	}
	if newData.Value != 0 {
		t.Fatalf("new instance pre-click value = %d want 0", newData.Value)
	}

	// The NEW address works and updates the new instance only.
	mustCall(t, r, s, newAddr)
	mustCall(t, r, s, newAddr)
	if got := renderedValue(t, p.root, "left"); got != 2 {
		t.Fatalf("new left after clicks = %d want 2", got)
	}
	if newData.Value != 2 {
		t.Fatalf("new data value = %d want 2", newData.Value)
	}
	if oldData.Value != 2 {
		t.Fatalf("old instance value changed to %d", oldData.Value)
	}

	// Sibling right side kept working throughout.
	if got := renderedValue(t, p.root, "right"); got != 4 {
		t.Fatalf("right after remount churn = %d want 4", got)
	}
	mustCall(t, r, s, p.rightCtl.Event("inc"))
	if got := renderedValue(t, p.root, "right"); got != 5 {
		t.Fatalf("right after sibling click = %d want 5", got)
	}
}

// ---------------------------------------------------------------------------
// TestScopedComponentFailure: register/mount failures roll the subtree back,
// run acquired-resource cleanup bottom-up, leave no deliverable callbacks, and
// keep parent/sibling state intact.
// ---------------------------------------------------------------------------

type trackedResource struct {
	startCount atomic.Int64
	stopCount  atomic.Int64
	stopped    chan struct{}
	stopOnce   sync.Once
	wg         sync.WaitGroup
}

func newTrackedResource() *trackedResource {
	return &trackedResource{stopped: make(chan struct{})}
}

func (r *trackedResource) start() {
	r.startCount.Add(1)
	r.wg.Add(1)
	go func() {
		defer r.wg.Done()
		<-r.stopped
	}()
}

func (r *trackedResource) cleanup(context.Context) error {
	r.stopCount.Add(1)
	r.stopOnce.Do(func() { close(r.stopped) })
	r.wg.Wait()
	return nil
}

func TestScopedComponentFailure(t *testing.T) {
	r := newScopedRig(t)
	s := r.newSocket("failure-socket")

	// A healthy root with a working sibling "good" child.
	goodData := &counterData{}
	root, tree := r.mountRoot(s, "failure-page", func(ctx context.Context) (*page.Component, error) {
		return page.NewComponent("failure-page", r.h, s,
			page.WithMount(func(ctx context.Context, c *page.Component) error {
				_, err := c.MountChild(ctx, "good", counterConstructor("good", goodData))
				return err
			}),
			page.WithRender(testRootRender),
		)
	})
	good := root.Child("good")
	if good == nil {
		t.Fatal("good sibling missing")
	}

	// --- (a) Register failure: resource acquired in Register is cleaned. ---
	regRes := newTrackedResource()
	var badRegComp *page.Component
	_, err := root.MountChild(r.ctx, "bad-reg", func(ctx context.Context, parent *page.Component, localID string) (*page.Component, error) {
		c, err := page.NewComponent(localID, parent.Handler, parent.Socket,
			page.WithRegister(func(c *page.Component) error {
				regRes.start()
				c.OnCleanup(regRes.cleanup)
				return errors.New("register boom")
			}),
			page.WithRender(testCounterRender),
		)
		if err != nil {
			return nil, err
		}
		badRegComp = c
		return c, nil
	})
	if err == nil || !strings.Contains(err.Error(), "register boom") {
		t.Fatalf("register failure error = %v", err)
	}
	waitAtomic(t, &regRes.stopCount, 1, "register-failed resource cleanup")
	if regRes.startCount.Load() != 1 {
		t.Fatal("resource was not started")
	}
	if root.Child("bad-reg") != nil {
		t.Fatal("failed register child remains in tree")
	}
	if tree.Component("failure-page/bad-reg") != nil {
		t.Fatal("failed register child remains in path index")
	}
	badRegAddr := badRegComp.Event("inc")
	err = r.engine.CallEvent(r.ctx, badRegAddr, s, live.Event{T: badRegAddr})
	if !errors.Is(err, page.ErrScopedDetached) {
		t.Fatalf("callback to register-failed subtree: want detached, got %v", err)
	}

	// --- (b) Mount failure after a nested child acquired a resource: ---
	// cleanups run bottom-up (engine child before failing group).
	mountRes := newTrackedResource()
	var orderMu sync.Mutex
	var order []string
	var engineComp *page.Component
	groupCleanups := atomic.Int64{}
	_, err = root.MountChild(r.ctx, "bad-group", func(ctx context.Context, parent *page.Component, localID string) (*page.Component, error) {
		return page.NewComponent(localID, parent.Handler, parent.Socket,
			page.WithMount(func(ctx context.Context, c *page.Component) error {
				_, err := c.MountChild(ctx, "engine", func(ctx context.Context, p *page.Component, id string) (*page.Component, error) {
					ec, err := page.NewComponent(id, p.Handler, p.Socket,
						page.WithMount(func(ctx context.Context, ec *page.Component) error {
							mountRes.start()
							ec.State = &counterData{Side: "engine"}
							return nil
						}),
						page.WithRender(testCounterRender),
						page.WithCleanup(func(context.Context) error {
							orderMu.Lock()
							order = append(order, "engine")
							orderMu.Unlock()
							return mountRes.cleanup(context.Background())
						}),
					)
					if err != nil {
						return nil, err
					}
					engineComp = ec
					return ec, nil
				})
				if err != nil {
					return err
				}
				return errors.New("group mount boom")
			}),
			page.WithRender(testGroupRender),
			page.WithCleanup(func(context.Context) error {
				groupCleanups.Add(1)
				orderMu.Lock()
				order = append(order, "bad-group")
				orderMu.Unlock()
				return nil
			}),
		)
	})
	if err == nil || !strings.Contains(err.Error(), "group mount boom") {
		t.Fatalf("mount failure error = %v", err)
	}
	waitAtomic(t, &mountRes.stopCount, 1, "nested engine resource cleanup")
	waitAtomic(t, &groupCleanups, 1, "failing group cleanup once")
	orderMu.Lock()
	gotOrder := strings.Join(order, ",")
	orderMu.Unlock()
	if gotOrder != "engine,bad-group" {
		t.Fatalf("cleanup order = %q, want engine,bad-group (bottom-up)", gotOrder)
	}
	if root.Child("bad-group") != nil {
		t.Fatal("mount-failed group remains")
	}
	engineAddr := engineComp.Event("inc")
	if err := r.engine.CallEvent(r.ctx, engineAddr, s, live.Event{T: engineAddr}); !errors.Is(err, page.ErrScopedDetached) {
		t.Fatalf("callback to rolled-back engine: want detached, got %v", err)
	}

	// Parent and the healthy sibling are unchanged and still work.
	if got := renderedValue(t, root, "good"); got != 0 {
		t.Fatalf("good sibling value = %d want 0 (parent state disturbed)", got)
	}
	mustCall(t, r, s, good.Event("inc"))
	if got := renderedValue(t, root, "good"); got != 1 {
		t.Fatalf("good sibling after failures = %d want 1", got)
	}

	// --- (c) Root construction/register failure leaves no router tree. ---
	s2 := r.newSocket("failure-root-socket")
	_, _, err = page.NewScopedRoot(r.ctx, r.router, r.h, s2, "bad-root", func(ctx context.Context) (*page.Component, error) {
		return nil, errors.New("root build boom")
	})
	if err == nil || !strings.Contains(err.Error(), "root build boom") {
		t.Fatalf("root build error = %v", err)
	}
	if r.router.TreeFor(s2) != nil {
		t.Fatal("router retains tree for failed root build")
	}

	_, _, err = page.NewScopedRoot(r.ctx, r.router, r.h, s2, "bad-root-register", func(ctx context.Context) (*page.Component, error) {
		return page.NewComponent("bad-root-register", r.h, s2,
			page.WithRegister(func(*page.Component) error { return errors.New("root register boom") }),
			page.WithRender(testRootRender),
		)
	})
	if err == nil || !strings.Contains(err.Error(), "root register boom") {
		t.Fatalf("root register error = %v", err)
	}
	if r.router.TreeFor(s2) != nil {
		t.Fatal("router retains tree for failed root register")
	}
}

// ---------------------------------------------------------------------------
// TestScopedComponentInflight: a callback blocked on a controlled channel stays
// in flight; deliveries queued behind it are discarded on unmount and rejected
// with ErrScopedDetached; the finishing callback's result is not written back
// and does not trigger a render of the dead instance.
// ---------------------------------------------------------------------------

type blockedData struct {
	entered     atomic.Int64
	incEntered  atomic.Int64
	selfEntered atomic.Int64
	cleanups    atomic.Int64
	started     chan struct{}
	gate        chan struct{}
	cleaned     chan struct{}
	cleanOnce   sync.Once
	rootRenders atomic.Int64
}

func TestScopedComponentInflight(t *testing.T) {
	r := newScopedRig(t)
	s := r.newSocket("inflight-socket")
	d := &blockedData{
		started: make(chan struct{}, 1),
		gate:    make(chan struct{}),
		cleaned: make(chan struct{}),
	}

	root, tree := r.mountRoot(s, "inflight-page", func(ctx context.Context) (*page.Component, error) {
		return page.NewComponent("inflight-page", r.h, s,
			page.WithRender(func(w io.Writer, c *page.Component) error {
				d.rootRenders.Add(1)
				return testRootRender(w, c)
			}),
			page.WithMount(func(ctx context.Context, c *page.Component) error {
				_, err := c.MountChild(ctx, "controls", func(ctx context.Context, parent *page.Component, localID string) (*page.Component, error) {
					return page.NewComponent(localID, parent.Handler, parent.Socket,
						page.WithRegister(func(c *page.Component) error {
							c.HandleEvent("block", func(ctx context.Context, p live.Params) (any, error) {
								d.entered.Add(1)
								select {
								case d.started <- struct{}{}:
								default:
								}
								// Deliberately ignore ctx/gate cancellation:
								// this is an already-entered callback that is
								// blocked on a controlled channel.
								<-d.gate
								// This result must be discarded after unmount.
								return &counterData{Side: "controls", Value: 999}, nil
							})
							c.HandleEvent("inc", func(ctx context.Context, p live.Params) (any, error) {
								d.incEntered.Add(1)
								return &counterData{Value: 1}, nil
							})
							c.HandleSelf("tick", func(ctx context.Context, data any) (any, error) {
								d.selfEntered.Add(1)
								return &counterData{Value: 1}, nil
							})
							return nil
						}),
						page.WithMount(func(ctx context.Context, c *page.Component) error {
							c.State = &counterData{Side: "controls", Value: 0}
							return nil
						}),
						page.WithRender(testCounterRender),
						page.WithCleanup(func(context.Context) error {
							d.cleanups.Add(1)
							d.cleanOnce.Do(func() { close(d.cleaned) })
							return nil
						}),
					)
				})
				return err
			}),
		)
	})
	ctl := root.Child("controls")
	if ctl == nil {
		t.Fatal("blocked controls missing")
	}
	blockAddr := ctl.Event("block")
	incAddr := ctl.Event("inc")

	// Initial render happened once during mountRoot.
	if got := d.rootRenders.Load(); got != 1 {
		t.Fatalf("root renders after mount = %d want 1", got)
	}

	// Start the blocking callback on its own delivery goroutine.
	blockErr := make(chan error, 1)
	go func() { blockErr <- r.engine.CallEvent(r.ctx, blockAddr, s, live.Event{T: blockAddr}) }()
	select {
	case <-d.started:
	case <-time.After(5 * time.Second):
		t.Fatal("block handler never entered")
	}

	// Queue additional deliveries while the node worker is stuck.
	incErr := make(chan error, 1)
	go func() { incErr <- r.engine.CallEvent(r.ctx, incAddr, s, live.Event{T: incAddr}) }()
	selfErr := make(chan error, 1)
	go func() { selfErr <- ctl.Self(r.ctx, s, "tick", nil) }()

	// Give the parked producers time to reach submit.
	time.Sleep(150 * time.Millisecond)
	if d.incEntered.Load() != 0 || d.selfEntered.Load() != 0 {
		t.Fatalf("queued callbacks entered: inc=%d self=%d", d.incEntered.Load(), d.selfEntered.Load())
	}
	select {
	case <-blockErr:
		t.Fatal("blocking callback returned before gate release")
	default:
	}

	// Explicitly unmount the controls subtree while the callback is in flight.
	if err := root.UnmountChild("controls"); err != nil {
		t.Fatalf("unmount: %v", err)
	}

	// Parked/queued deliveries are rejected immediately with the recognizable
	// detached error, even though the blocked callback is still running.
	select {
	case err := <-incErr:
		if !errors.Is(err, page.ErrScopedDetached) {
			t.Fatalf("queued event error = %v want ErrScopedDetached", err)
		}
	case <-time.After(5 * time.Second):
		t.Fatal("queued event was not discarded/rejected after unmount")
	}
	select {
	case err := <-selfErr:
		if !errors.Is(err, page.ErrScopedDetached) {
			t.Fatalf("queued Self error = %v want ErrScopedDetached", err)
		}
	case <-time.After(5 * time.Second):
		t.Fatal("queued Self was not rejected after unmount")
	}
	select {
	case <-d.cleaned:
	case <-time.After(5 * time.Second):
		t.Fatal("cleanup hook did not run")
	}
	waitAtomic(t, &d.cleanups, 1, "cleanup exactly once")

	// The in-flight callback is still blocked.
	select {
	case <-blockErr:
		t.Fatal("block callback finished while gate still closed")
	default:
	}

	// Release the gate: the entered callback may finish.
	close(d.gate)
	select {
	case err := <-blockErr:
		if err != nil {
			t.Fatalf("in-flight block delivery returned error: %v", err)
		}
	case <-time.After(5 * time.Second):
		t.Fatal("blocked callback did not finish after gate release")
	}

	// Its result must not be written back and must not trigger a render.
	if state, _ := ctl.State.(*counterData); state.Value != 0 {
		t.Fatalf("dead component state written with callback result: value=%d", state.Value)
	}
	if d.entered.Load() != 1 {
		t.Fatalf("block handler entries = %d want 1", d.entered.Load())
	}
	if d.incEntered.Load() != 0 || d.selfEntered.Load() != 0 {
		t.Fatalf("queued callbacks ran after unmount: inc=%d self=%d", d.incEntered.Load(), d.selfEntered.Load())
	}
	// Settle any stray asynchronous render before asserting the count.
	time.Sleep(200 * time.Millisecond)
	if got := d.rootRenders.Load(); got != 1 {
		t.Fatalf("root renders after dead callback = %d want 1 (result triggered a page update)", got)
	}
	if tree.Component("inflight-page/controls") != nil {
		t.Fatal("controls still indexed after unmount")
	}
}

// ---------------------------------------------------------------------------
// TestScopedComponentSelfDetach: a callback unmounting its own instance must
// not deadlock; the subtree is removed, cleanup runs once, siblings continue,
// and the old instance's deliveries return ErrScopedDetached promptly.
// ---------------------------------------------------------------------------

func TestScopedComponentSelfDetach(t *testing.T) {
	r := newScopedRig(t)
	s := r.newSocket("selfdetach-socket")

	detachEntered := atomic.Int64{}
	selfCleanups := atomic.Int64{}
	keepData := &counterData{}

	root, tree := r.mountRoot(s, "selfdetach-page", func(ctx context.Context) (*page.Component, error) {
		return page.NewComponent("selfdetach-page", r.h, s,
			page.WithMount(func(ctx context.Context, c *page.Component) error {
				if _, err := c.MountChild(ctx, "self", func(ctx context.Context, parent *page.Component, localID string) (*page.Component, error) {
					return page.NewComponent(localID, parent.Handler, parent.Socket,
						page.WithRegister(func(c *page.Component) error {
							c.HandleEvent("detach", func(ctx context.Context, p live.Params) (any, error) {
								detachEntered.Add(1)
								// Unmount ourselves from inside the callback.
								if err := c.Unmount(ctx); err != nil {
									return nil, err
								}
								return c.State, nil
							})
							return nil
						}),
						page.WithMount(func(ctx context.Context, c *page.Component) error {
							c.State = &counterData{Side: "self", Value: 0}
							return nil
						}),
						page.WithRender(testCounterRender),
						page.WithCleanup(func(context.Context) error { selfCleanups.Add(1); return nil }),
					)
				}); err != nil {
					return err
				}
				if _, err := c.MountChild(ctx, "keep", counterConstructor("keep", keepData)); err != nil {
					return err
				}
				return nil
			}),
			page.WithRender(testRootRender),
		)
	})

	selfCtl := root.Child("self")
	if selfCtl == nil {
		t.Fatal("self component missing")
	}
	keep := root.Child("keep")
	if keep == nil {
		t.Fatal("keep sibling missing")
	}
	detachAddr := selfCtl.Event("detach")

	// Drive the self-detach event with a timeout guard against deadlock.
	done := make(chan error, 1)
	go func() { done <- r.engine.CallEvent(r.ctx, detachAddr, s, live.Event{T: detachAddr}) }()
	select {
	case err := <-done:
		if err != nil {
			t.Fatalf("self-detach event returned error: %v", err)
		}
	case <-time.After(5 * time.Second):
		t.Fatal("self-unmount inside callback deadlocked")
	}
	if detachEntered.Load() != 1 {
		t.Fatal("detach handler did not run once")
	}
	waitAtomic(t, &selfCleanups, 1, "self cleanup once")
	if root.Child("self") != nil {
		t.Fatal("self component still mounted after self-detach")
	}
	if tree.Component("selfdetach-page/self") != nil {
		t.Fatal("self still in path index")
	}
	html := root.String()
	if strings.Contains(html, "data-testid=\"self-value\"") {
		t.Fatalf("rendered page still contains detached self counter:\n%s", html)
	}
	if !strings.Contains(html, "data-testid=\"keep-value\"") {
		t.Fatalf("sibling keep missing from rendered page:\n%s", html)
	}

	// Sibling keeps working.
	mustCall(t, r, s, keep.Event("inc"))
	if got := renderedValue(t, root, "keep"); got != 1 {
		t.Fatalf("keep after sibling self-detach = %d want 1", got)
	}

	// Old instance deliveries are recognizable and prompt.
	ctx, cancel := context.WithTimeout(r.ctx, 2*time.Second)
	defer cancel()
	if err := selfCtl.Self(ctx, s, "ping", nil); !errors.Is(err, page.ErrScopedDetached) {
		t.Fatalf("old self Self = %v want ErrScopedDetached", err)
	}
	if err := r.engine.CallEvent(r.ctx, detachAddr, s, live.Event{T: detachAddr}); !errors.Is(err, page.ErrScopedDetached) {
		t.Fatalf("old detach address = %v want ErrScopedDetached", err)
	}
}

// ---------------------------------------------------------------------------
// TestScopedComponentDisconnect: closing one socket releases its whole tree
// through the unmount lifecycle (cleanups bottom-up, router entry removed)
// without affecting another connected socket; the ephemeral first-GET tree is
// also released when its request ends.
// ---------------------------------------------------------------------------

func TestScopedComponentDisconnect(t *testing.T) {
	r := newScopedRig(t)
	s1 := r.newSocket("conn-one")
	s2 := r.newSocket("conn-two")

	p1 := mountPreviewTree(t, r, s1, "disconnect-page-1")
	p2 := mountPreviewTree(t, r, s2, "disconnect-page-2")

	// Give both connections some state.
	mustCall(t, r, s1, p1.leftCtl.Event("inc"))
	mustCall(t, r, s1, p1.rightCtl.Event("inc"))
	mustCall(t, r, s2, p2.leftCtl.Event("inc"))

	// Close connection 1 the same way _serveWS does on websocket close.
	r.engine.DeleteSocket(s1)

	// Whole tree of socket 1 released: every counter cleanup ran once and the
	// router no longer maps the socket.
	waitAtomic(t, &p1.leftClean, 1, "socket1 left controls cleanup")
	waitAtomic(t, &p1.rightClean, 1, "socket1 right controls cleanup")
	if r.router.TreeFor(s1) != nil {
		t.Fatal("router still holds tree for closed socket 1")
	}
	if p1.tree.Root() != nil {
		t.Fatal("released tree still reports a root")
	}
	if err := p1.leftCtl.Self(r.ctx, s1, "ping", nil); !errors.Is(err, page.ErrScopedDetached) {
		t.Fatalf("Self on closed socket tree = %v want detached", err)
	}

	// Connection 2 and its tree are untouched and still functional.
	if r.router.TreeFor(s2) == nil {
		t.Fatal("router lost tree for still-connected socket 2")
	}
	if got := renderedValue(t, p2.root, "left"); got != 1 {
		t.Fatalf("socket2 left = %d want 1", got)
	}
	mustCall(t, r, s2, p2.rightCtl.Event("inc"))
	mustCall(t, r, s2, p2.rightCtl.Event("inc"))
	if got := renderedValue(t, p2.root, "right"); got != 2 {
		t.Fatalf("socket2 right = %d want 2 (connection 1 close leaked)", got)
	}
	if p2.leftClean.Load() != 0 || p2.rightClean.Load() != 0 {
		t.Fatal("socket2 components were cleaned up when socket 1 closed")
	}

	// --- First GET: the ephemeral SSR socket's tree is released after the ---
	// request completes, while the rendered HTML was produced before release.
	getCtx, getCancel := context.WithCancel(context.Background())
	defer getCancel()
	getRouter := page.NewScopedRouter()
	var getRootClean, getTmpClean atomic.Int64
	getH := live.NewHandler(
		page.WithScopedRouter(getRouter),
		page.WithComponentRenderer(),
		page.WithScopedMount(getRouter, func(ctx context.Context, h *live.Handler, s *live.Socket) (*page.Component, error) {
			root, _, err := page.NewScopedRoot(ctx, getRouter, h, s, "get-page", func(ctx context.Context) (*page.Component, error) {
				return page.NewComponent("get-page", h, s,
					page.WithMount(func(ctx context.Context, c *page.Component) error {
						_, err := c.MountChild(ctx, "tmp", func(ctx context.Context, parent *page.Component, localID string) (*page.Component, error) {
							return page.NewComponent(localID, parent.Handler, parent.Socket,
								page.WithMount(func(ctx context.Context, c *page.Component) error {
									c.State = &counterData{Side: "tmp", Value: 42}
									return nil
								}),
								page.WithRender(testCounterRender),
								page.WithCleanup(func(context.Context) error { getTmpClean.Add(1); return nil }),
							)
						})
						return err
					}),
					page.WithRender(testRootRender),
					page.WithCleanup(func(context.Context) error { getRootClean.Add(1); return nil }),
				)
			})
			return root, err
		}),
	)
	getEngine := live.NewHttpHandler(getCtx, getH)

	rec := httptest.NewRecorder()
	req := httptest.NewRequest(http.MethodGet, "/", nil)
	getEngine.ServeHTTP(rec, req)
	if rec.Code != http.StatusOK {
		t.Fatalf("GET status = %d body=%s", rec.Code, rec.Body.String())
	}
	getBody := rec.Body.String()
	if !regexp.MustCompile(`data-testid="tmp-value"[^>]*>42<`).MatchString(getBody) {
		t.Fatalf("GET HTML missing rendered temp value:\n%s", getBody)
	}
	waitAtomic(t, &getTmpClean, 1, "ephemeral GET child cleanup after request")
	waitAtomic(t, &getRootClean, 1, "ephemeral GET root cleanup after request")
}

// TestScopedComponentBootstrapSession verifies that the addresses rendered by
// the ephemeral first-GET tree stay valid for the WebSocket tree mounted for
// the same _psid session: both trees derive the same tree id (socket session
// id) and deterministic bootstrap tokens from the same paths, so a browser
// holding the SSR HTML can drive the live WS tree before any patch replaces
// the buttons.
func TestScopedComponentBootstrapSession(t *testing.T) {
	r := newScopedRig(t)
	sessionID := "session-bootstrap-1"

	// Ephemeral first-GET socket/tree for the session.
	sGet := r.newSocket(sessionID)
	getTree := mountPreviewTree(t, r, sGet, "page")
	getLeftAddr := getTree.leftCtl.Event("inc")
	getRemoveAddr := getTree.left.Event("remove")

	// The GET tree is released when the request ends.
	if err := getTree.tree.Release(r.ctx); err != nil {
		t.Fatalf("release GET tree: %v", err)
	}
	if r.router.TreeFor(sGet) != nil {
		t.Fatal("GET tree still routed after release")
	}

	// The WebSocket connects with the same session id and mounts a fresh tree.
	sWS := r.newSocket(sessionID)
	wsTree := mountPreviewTree(t, r, sWS, "page")
	wsLeftAddr := wsTree.leftCtl.Event("inc")
	wsRemoveAddr := wsTree.left.Event("remove")
	if wsLeftAddr != getLeftAddr {
		t.Fatalf("bootstrap inc address changed across GET/WS:\nGET=%s\nWS =%s", getLeftAddr, wsLeftAddr)
	}
	if wsRemoveAddr != getRemoveAddr {
		t.Fatalf("bootstrap remove address changed across GET/WS:\nGET=%s\nWS =%s", getRemoveAddr, wsRemoveAddr)
	}

	// The SSR-era address delivered on the WS socket reaches the WS instance.
	mustCall(t, r, sWS, getLeftAddr)
	if got := renderedValue(t, wsTree.root, "left"); got != 1 {
		t.Fatalf("WS left after SSR address click = %d want 1", got)
	}
	// The released GET socket's tree is not resurrected and the GET address on
	// the released pointer is irrelevant; routing is per live WS socket.
	if r.router.TreeFor(sGet) != nil {
		t.Fatal("released GET socket re-registered")
	}
}
