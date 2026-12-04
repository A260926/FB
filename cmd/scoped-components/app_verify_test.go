package main

import (
	"context"
	"errors"
	"strings"
	"testing"
	"time"

	"github.com/jfyne/live"
	"github.com/jfyne/live/page"
)

// TestDemoAppInProcess drives the exact dual-preview application used by
// `--self-test` through the real Engine event hook and scoped tree, without
// binding a TCP port. It also exercises the HTML/role extraction helpers the
// network self-test relies on.
func TestDemoAppInProcess(t *testing.T) {
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()

	router := page.NewScopedRouter()
	stats := &DemoStats{Cleanups: map[string]int64{}}
	h := NewDemoHandler(router, stats)
	engine := live.NewHttpHandler(ctx, h)
	s := live.NewSocket(ctx, engine, live.SocketID("demo-verify"))
	t.Cleanup(func() { _ = router.TreeFor(s).Release(context.Background()) })

	data, err := h.MountHandler(ctx, s)
	if err != nil {
		t.Fatalf("MountHandler: %v", err)
	}
	root, ok := data.(*page.Component)
	if !ok {
		t.Fatalf("mount data type %T", data)
	}
	s.Assign(root)

	leftGroup := root.Child(sideLeft)
	rightGroup := root.Child(sideRight)
	if leftGroup == nil || rightGroup == nil {
		t.Fatal("initial groups missing")
	}
	leftCtl := leftGroup.Child(controlID)
	rightCtl := rightGroup.Child(controlID)
	if leftCtl == nil || rightCtl == nil {
		t.Fatal("initial controls missing")
	}

	initialHTML := root.String()
	if !strings.Contains(initialHTML, `data-testid="left-value">0<`) {
		t.Fatalf("initial left value not rendered:\n%s", initialHTML)
	}
	if !strings.Contains(initialHTML, `data-testid="right-value">0<`) {
		t.Fatalf("initial right value not rendered:\n%s", initialHTML)
	}

	// The self-test client extracts roles/values from the rendered HTML.
	tab := &selfTestTab{roles: map[string]string{}, values: map[string]string{}}
	scanHTMLInto(initialHTML, tab)
	for _, role := range []string{"left-inc", "left-dec", "remove-left", "right-inc", "right-dec", "remove-right"} {
		if tab.role(role) == "" {
			t.Fatalf("role %q not extracted from initial HTML", role)
		}
	}
	if !strings.HasPrefix(tab.role("left-inc"), "scoped:") ||
		!strings.Contains(tab.role("left-inc"), "/left/controls:inc:") {
		t.Fatalf("left-inc address not scoped to left/controls: %q", tab.role("left-inc"))
	}
	if tab.values["left-value"] != "0" || tab.values["right-value"] != "0" {
		t.Fatalf("initial values extracted = %q/%q", tab.values["left-value"], tab.values["right-value"])
	}
	if tab.role("add-left") != "" {
		t.Fatal("add-left role must not exist while the left group is mounted")
	}

	// Patch-fragment extraction used after increments/removals.
	scanHTMLInto(`<span class="counter-value" data-testid="left-value" _l_0_1_0_0_0="">7</span>`, tab)
	if tab.value("left-value") != "7" {
		t.Fatalf("patch value extraction = %q want 7", tab.value("left-value"))
	}
	scanHTMLInto(`<div class="empty-slot"><button class="primary" data-role="add-left" live-click="scoped:tree:live-page:add-left:token">remount</button></div>`, tab)
	if tab.role("add-left") != "scoped:tree:live-page:add-left:token" {
		t.Fatalf("add-left role extraction = %q", tab.role("add-left"))
	}

	// Drive increments through the engine hook, exactly like a WS frame.
	leftInc := leftCtl.Event("inc")
	for range 2 {
		if err := engine.CallEvent(ctx, leftInc, s, live.Event{T: leftInc}); err != nil {
			t.Fatalf("left inc: %v", err)
		}
	}
	if html := root.String(); !strings.Contains(html, `data-testid="left-value">2<`) {
		t.Fatalf("left value after increments:\n%s", html)
	}
	rightInc := rightCtl.Event("inc")
	if err := engine.CallEvent(ctx, rightInc, s, live.Event{T: rightInc}); err != nil {
		t.Fatalf("right inc: %v", err)
	}
	if html := root.String(); !strings.Contains(html, `data-testid="right-value">1<`) {
		t.Fatalf("right value after increment:\n%s", html)
	}

	// Close (self-unmount) the left side via its group remove event.
	removeLeft := leftGroup.Event("remove")
	if err := engine.CallEvent(ctx, removeLeft, s, live.Event{T: removeLeft}); err != nil {
		t.Fatalf("remove-left: %v", err)
	}
	deadline := time.Now().Add(5 * time.Second)
	for time.Now().Before(deadline) {
		if root.Child(sideLeft) == nil {
			break
		}
		time.Sleep(10 * time.Millisecond)
	}
	if root.Child(sideLeft) != nil {
		t.Fatal("left group still mounted after remove event")
	}
	afterRemove := root.String()
	if strings.Contains(afterRemove, `data-testid="left-value"`) {
		t.Fatalf("removed left counter still rendered:\n%s", afterRemove)
	}
	if !strings.Contains(afterRemove, `data-role="add-left"`) {
		t.Fatalf("remount button missing after left removal:\n%s", afterRemove)
	}
	snap := stats.Snapshot()
	if snap["controls-left"] != 1 || snap["group-left"] != 1 {
		t.Fatalf("left cleanup counts after remove = %v", snap)
	}
	if snap["controls-right"] != 0 {
		t.Fatalf("right cleanup ran while right still mounted: %v", snap)
	}

	// Reopen the left side through the root add event; the new instance must
	// start at 0 with a fresh address.
	addLeft := root.Event("add-left")
	if err := engine.CallEvent(ctx, addLeft, s, live.Event{T: addLeft}); err != nil {
		t.Fatalf("add-left: %v", err)
	}
	newLeft := root.Child(sideLeft)
	if newLeft == nil {
		t.Fatal("left group not remounted")
	}
	newLeftCtl := newLeft.Child(controlID)
	if newLeftCtl == nil {
		t.Fatal("remounted controls missing")
	}
	newLeftAddr := newLeftCtl.Event("inc")
	if newLeftAddr == leftInc {
		t.Fatal("remounted counter reused the old address")
	}
	if html := root.String(); !strings.Contains(html, `data-testid="left-value">0<`) {
		t.Fatalf("remounted left should start at 0:\n%s", html)
	}
	if err := engine.CallEvent(ctx, newLeftAddr, s, live.Event{T: newLeftAddr}); err != nil {
		t.Fatalf("new left inc: %v", err)
	}
	if html := root.String(); !strings.Contains(html, `data-testid="left-value">1<`) {
		t.Fatalf("remounted left after inc:\n%s", html)
	}

	// The old address is now rejected and cannot touch the new instance.
	if err := engine.CallEvent(ctx, leftInc, s, live.Event{T: leftInc}); !errors.Is(err, page.ErrScopedDetached) {
		t.Fatalf("old left address after remount = %v want detached", err)
	}
	if html := root.String(); !strings.Contains(html, `data-testid="left-value">1<`) {
		t.Fatalf("new left value changed by stale address:\n%s", html)
	}

	// The right side remained at 1 throughout.
	if html := root.String(); !strings.Contains(html, `data-testid="right-value">1<`) {
		t.Fatalf("right side disturbed by left churn:\n%s", html)
	}
}
