// Command scoped-components is a runnable demonstration of explicit parent-child
// scoped components.
//
// The Live page renders two independent preview groups ("left" and "right").
// Each group is a parent component whose child is a counter with the same
// parent-local ID "controls". The two counters therefore share a local name but
// are distinct mounted instances, and the same layout opened in another browser
// tab (another live.Socket) gets its own independent tree.
//
// Run the server:
//
//	go run ./cmd/scoped-components
//
// Then open http://localhost:8080 in two browser tabs. The --self-test flag
// drives the same layout over local HTTP/WebSocket (two connections), exercises
// counter increments/decrements, removes and re-adds one side through the
// explicit mount/unmount API, replays a stale button address, and asserts that
// the other side and the other connection never change.
package main

import (
	"context"
	"io"
	"sync"

	"github.com/jfyne/live"
	"github.com/jfyne/live/page"
)

// demoRootID is the stable ID of the page root within its socket tree.
const demoRootID = "live-page"

// sideLeft / sideRight are the two parent-local group IDs. Each group owns a
// child whose local ID is "controls".
const (
	sideLeft  = "left"
	sideRight = "right"
	controlID = "controls"
)

// DemoStats records lifecycle events for observability (and is reused by tests
// of the example wiring). Every node appends a cleanup hook that increments the
// corresponding counter exactly once. Cleanups for different sockets and
// subtrees run on different goroutines, so the map is guarded.
type DemoStats struct {
	mu       sync.Mutex
	Cleanups map[string]int64
}

// Record increments the named cleanup counter.
func (s *DemoStats) Record(name string) {
	if s == nil {
		return
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.Cleanups == nil {
		s.Cleanups = map[string]int64{}
	}
	s.Cleanups[name]++
}

// Snapshot returns a copy of the cleanup counters.
func (s *DemoStats) Snapshot() map[string]int64 {
	if s == nil {
		return nil
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	out := make(map[string]int64, len(s.Cleanups))
	for k, v := range s.Cleanups {
		out[k] = v
	}
	return out
}

// NewDemoHandler wires the dual-preview application onto a live.Handler. The
// router must be shared with the mount constructor so scoped event addresses
// resolve to the socket's tree.
func NewDemoHandler(router *page.ScopedRouter, stats *DemoStats) *live.Handler {
	h := live.NewHandler(
		page.WithScopedRouter(router),
		page.WithScopedMount(router, func(ctx context.Context, h *live.Handler, s *live.Socket) (*page.Component, error) {
			return NewDemoRoot(ctx, router, h, s, stats)
		}),
		page.WithComponentRenderer(),
	)
	return h
}

// NewDemoRoot creates the page root scoped tree. The tree is registered with
// the router and released through the handler unmount lifecycle; the root
// component is returned as the socket's render state.
func NewDemoRoot(ctx context.Context, router *page.ScopedRouter, h *live.Handler, s *live.Socket, stats *DemoStats) (*page.Component, error) {
	root, _, err := page.NewScopedRoot(ctx, router, h, s, demoRootID, func(ctx context.Context) (*page.Component, error) {
		return page.NewComponent(demoRootID, h, s,
			page.WithRegister(demoRootRegister(stats)),
			page.WithMount(demoRootMount(stats)),
			page.WithRender(demoRootRender),
			page.WithCleanup(demoCleanup(stats, demoRootID)),
		)
	})
	return root, err
}

// RootState is the page root state. Structural children live in the scoped
// tree; the state only carries a marker so handlers always return non-nil.
type RootState struct {
	Title string
}

func demoRootMount(stats *DemoStats) page.MountHandler {
	return func(ctx context.Context, c *page.Component) error {
		c.State = &RootState{Title: "Scoped Preview Controls"}
		// Initially mount both preview groups. Each group mounts its own
		// "controls" child, so the same local ID exists twice under different
		// parents and must not collide.
		if _, err := c.MountChild(ctx, sideLeft, newGroupConstructor(sideLeft, stats)); err != nil {
			return err
		}
		if _, err := c.MountChild(ctx, sideRight, newGroupConstructor(sideRight, stats)); err != nil {
			return err
		}
		return nil
	}
}

func demoRootRegister(stats *DemoStats) page.RegisterHandler {
	return func(c *page.Component) error {
		// Add the left preview group after it was explicitly removed. The
		// remounted group (and its "controls" child) is a brand-new instance
		// with a fresh incarnation token.
		c.HandleEvent("add-left", func(ctx context.Context, p live.Params) (any, error) {
			if c.Child(sideLeft) != nil {
				return c.State, nil
			}
			if _, err := c.MountChild(ctx, sideLeft, newGroupConstructor(sideLeft, stats)); err != nil {
				return nil, err
			}
			return c.State, nil
		})
		c.HandleEvent("add-right", func(ctx context.Context, p live.Params) (any, error) {
			if c.Child(sideRight) != nil {
				return c.State, nil
			}
			if _, err := c.MountChild(ctx, sideRight, newGroupConstructor(sideRight, stats)); err != nil {
				return nil, err
			}
			return c.State, nil
		})
		return nil
	}
}

func demoRootRender(w io.Writer, c *page.Component) error {
	return page.HTML(`<!doctype html>
<html lang="zh-CN">
<head>
	<meta charset="utf-8">
	<meta name="viewport" content="width=device-width, initial-scale=1">
	<title>Scoped Preview Controls</title>
	<style>
		body { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Helvetica, Arial, sans-serif; margin: 2rem; background: #f6f7f9; color: #1f2937; }
		h1 { font-size: 1.4rem; }
		.preview-grid { display: grid; grid-template-columns: repeat(auto-fit, minmax(280px, 1fr)); gap: 1.25rem; max-width: 900px; }
		.preview-card { background: #fff; border: 1px solid #e5e7eb; border-radius: 12px; padding: 1.25rem; box-shadow: 0 1px 2px rgba(0,0,0,.04); }
		.group-head { display: flex; align-items: center; justify-content: space-between; gap: .5rem; margin-bottom: 1rem; }
		.group-title { font-weight: 600; }
		.counter { display: flex; align-items: center; gap: .75rem; }
		.counter-value { font-variant-numeric: tabular-nums; font-size: 1.6rem; min-width: 3ch; text-align: center; background: #eef2ff; border-radius: 8px; padding: .25rem .6rem; }
		button { font: inherit; border: 1px solid #d1d5db; background: #fff; border-radius: 8px; padding: .4rem .8rem; cursor: pointer; }
		button:hover { background: #f3f4f6; }
		button.primary { background: #4f46e5; border-color: #4f46e5; color: #fff; }
		button.danger { color: #b91c1c; border-color: #fecaca; }
		.empty-slot { border: 1px dashed #cbd5e1; border-radius: 10px; padding: 1.25rem; text-align: center; color: #64748b; }
	</style>
</head>
<body live-rendered="">
	<h1>两组独立预览控件（Scoped Components）</h1>
	<p>左右两组各有一个局部 ID 为 <code>controls</code> 的计数器；不同父级、不同标签页之间互不干扰。</p>
	<div class="preview-grid">
		<section class="preview-card" data-side="left" data-testid="left-slot">
			{{if HasChild "left"}}{{RenderChild "left"}}{{else}}
			<div class="empty-slot">
				<p>左侧控件已卸载</p>
				<button class="primary" data-role="add-left" live-click="{{Event "add-left"}}">重新挂载左侧</button>
			</div>
			{{end}}
		</section>
		<section class="preview-card" data-side="right" data-testid="right-slot">
			{{if HasChild "right"}}{{RenderChild "right"}}{{else}}
			<div class="empty-slot">
				<p>右侧控件已卸载</p>
				<button class="primary" data-role="add-right" live-click="{{Event "add-right"}}">重新挂载右侧</button>
			</div>
			{{end}}
		</section>
	</div>
	<script src="/live.js"></script>
</body>
</html>
`, c).Render(w)
}

// GroupState is the state of a side group parent.
type GroupState struct {
	Side  string
	Title string
}

// newGroupConstructor returns the ScopedChildConstructor for one side group.
// The group owns the inner "controls" counter and can unmount itself (closing
// the whole side subtree) from its remove button.
func newGroupConstructor(side string, stats *DemoStats) page.ScopedChildConstructor {
	title := map[string]string{"left": "左侧预览组", "right": "右侧预览组"}[side]
	return func(ctx context.Context, parent *page.Component, localID string) (*page.Component, error) {
		return page.NewComponent(localID, parent.Handler, parent.Socket,
			page.WithRegister(demoGroupRegister(side, stats)),
			page.WithMount(func(ctx context.Context, c *page.Component) error {
				c.State = &GroupState{Side: side, Title: title}
				// The inner preview counter uses the parent-local ID
				// "controls" in BOTH groups. Sibling uniqueness is scoped to
				// this group, so this is allowed.
				_, err := c.MountChild(ctx, controlID, newCounterConstructor(side, stats))
				return err
			}),
			page.WithRender(demoGroupRender),
			page.WithCleanup(demoCleanup(stats, "group-"+side)),
		)
	}
}

func demoGroupRegister(side string, stats *DemoStats) page.RegisterHandler {
	return func(c *page.Component) error {
		// The remove button detaches this whole group subtree from the page.
		// Calling Unmount from inside the callback is safe: the worker keeps
		// running the callback to completion and the framework discards the
		// dead instance's result.
		c.HandleEvent("remove", func(ctx context.Context, p live.Params) (any, error) {
			if err := c.Unmount(ctx); err != nil {
				return nil, err
			}
			return c.State, nil
		})
		return nil
	}
}

func demoGroupRender(w io.Writer, c *page.Component) error {
	st, _ := c.State.(*GroupState)
	if st == nil {
		st = &GroupState{Side: "unknown", Title: "预览组"}
	}
	return page.HTML(`<div class="group" data-group="{{.Side}}">
	<div class="group-head">
		<span class="group-title">{{.Title}}</span>
		<button class="danger" data-role="remove-{{.Side}}" live-click="{{Event "remove"}}">关闭{{.Title}}</button>
	</div>
	{{RenderChild "controls"}}
</div>
`, c).Render(w)
}

// CounterState is the per-instance counter state.
type CounterState struct {
	Side  string
	Value int
}

// newCounterConstructor builds the inner "controls" counter for a side.
func newCounterConstructor(side string, stats *DemoStats) page.ScopedChildConstructor {
	return func(ctx context.Context, parent *page.Component, localID string) (*page.Component, error) {
		return page.NewComponent(localID, parent.Handler, parent.Socket,
			page.WithRegister(demoCounterRegister(side)),
			page.WithMount(func(ctx context.Context, c *page.Component) error {
				c.State = &CounterState{Side: side, Value: 0}
				return nil
			}),
			page.WithRender(demoCounterRender),
			page.WithCleanup(demoCleanup(stats, "controls-"+side)),
		)
	}
}

func demoCounterRegister(side string) page.RegisterHandler {
	return func(c *page.Component) error {
		c.HandleEvent("inc", func(ctx context.Context, p live.Params) (any, error) {
			st, _ := c.State.(*CounterState)
			if st == nil {
				st = &CounterState{Side: side}
				c.State = st
			}
			st.Value++
			return st, nil
		})
		c.HandleEvent("dec", func(ctx context.Context, p live.Params) (any, error) {
			st, _ := c.State.(*CounterState)
			if st == nil {
				st = &CounterState{Side: side}
				c.State = st
			}
			st.Value--
			return st, nil
		})
		return nil
	}
}

func demoCounterRender(w io.Writer, c *page.Component) error {
	st, _ := c.State.(*CounterState)
	if st == nil {
		st = &CounterState{}
	}
	return page.HTML(`<div class="counter" data-counter="controls" data-side="{{.Side}}">
	<span class="counter-value" data-testid="{{.Side}}-value">{{.Value}}</span>
	<button class="primary" data-role="{{.Side}}-inc" live-click="{{Event "inc"}}">+</button>
	<button data-role="{{.Side}}-dec" live-click="{{Event "dec"}}">−</button>
</div>
`, c).Render(w)
}

// demoCleanup returns a cleanup hook that records exactly-once invocation.
func demoCleanup(stats *DemoStats, name string) page.CleanupFunc {
	return func(ctx context.Context) error {
		stats.Record(name)
		return nil
	}
}
