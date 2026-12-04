package main

import (
	"context"
	"encoding/json"
	"fmt"
	"io"
	"net"
	"net/http"
	"net/http/cookiejar"
	"net/url"
	"regexp"
	"strings"
	"sync"
	"time"

	"github.com/coder/websocket"

	"github.com/jfyne/live"
	"github.com/jfyne/live/page"
)

// runSelfTest starts the demo server on a loopback port and drives two
// independent browser-like connections through the real HTTP + WebSocket stack.
func runSelfTest(ctx context.Context) error {
	base, closeServer, err := startSelfTestServer(ctx)
	if err != nil {
		return fmt.Errorf("start server: %w", err)
	}
	defer closeServer()

	check := &selfCheck{}

	tabA, err := dialSelfTestTab(ctx, base, "A")
	if err != nil {
		return fmt.Errorf("dial tab A: %w", err)
	}
	defer tabA.close()
	tabB, err := dialSelfTestTab(ctx, base, "B")
	if err != nil {
		return fmt.Errorf("dial tab B: %w", err)
	}
	defer tabB.close()

	// --- Initial render: both tabs show two zero counters. ---
	check.waitValue(tabA, "left-value", "0", "A initial left=0")
	check.waitValue(tabA, "right-value", "0", "A initial right=0")
	check.waitValue(tabB, "left-value", "0", "B initial left=0")
	check.waitValue(tabB, "right-value", "0", "B initial right=0")
	check.check(tabA.role("left-inc") != "" && tabA.role("right-inc") != "", "A has scoped inc addresses")
	check.check(tabB.role("left-inc") != "" && tabB.role("right-inc") != "", "B has scoped inc addresses")
	check.check(tabA.role("left-inc") != tabB.role("left-inc"), "same local name on different sockets gets distinct addresses")

	// --- Drive the second connection (the "other tab") to known values. ---
	for range 3 {
		if err := tabB.click(ctx, "left-inc"); err != nil {
			return fmt.Errorf("B left-inc: %w", err)
		}
	}
	check.waitValue(tabB, "left-value", "3", "B left counter reaches 3")
	for range 5 {
		if err := tabB.click(ctx, "right-inc"); err != nil {
			return fmt.Errorf("B right-inc: %w", err)
		}
	}
	check.waitValue(tabB, "right-value", "5", "B right counter reaches 5")
	bLeftAddr := tabB.role("left-inc")
	bRightAddr := tabB.role("right-inc")

	// --- Drive connection A independently. ---
	for range 2 {
		if err := tabA.click(ctx, "left-inc"); err != nil {
			return fmt.Errorf("A left-inc: %w", err)
		}
	}
	check.waitValue(tabA, "left-value", "2", "A left counter reaches 2")
	for range 7 {
		if err := tabA.click(ctx, "right-inc"); err != nil {
			return fmt.Errorf("A right-inc: %w", err)
		}
	}
	check.waitValue(tabA, "right-value", "7", "A right counter reaches 7")

	// The other connection must be untouched by A's activity.
	check.check(tabB.value("left-value") == "3", "B left stays 3 while A is driven (got %q)", tabB.value("left-value"))
	check.check(tabB.value("right-value") == "5", "B right stays 5 while A is driven (got %q)", tabB.value("right-value"))
	check.check(tabB.role("left-inc") == bLeftAddr && tabB.role("right-inc") == bRightAddr, "B addresses unchanged")

	// --- Close (unmount) A's left side, then reopen (remount) it. ---
	oldLeftInc := tabA.role("left-inc")
	oldLeftRemove := tabA.role("remove-left")
	check.check(oldLeftInc != "" && oldLeftRemove != "", "captured A left addresses before removal")

	if err := tabA.click(ctx, "remove-left"); err != nil {
		return fmt.Errorf("A remove-left: %w", err)
	}
	check.waitRole(tabA, "add-left", "A left slot shows remount button after close")

	// Reopen the left side at the same position. The new counter is a fresh
	// instance starting at 0 with a new incarnation address.
	if err := tabA.click(ctx, "add-left"); err != nil {
		return fmt.Errorf("A add-left: %w", err)
	}
	check.waitValue(tabA, "left-value", "0", "remounted A left starts at 0")
	check.waitUntil(5*time.Second, func() bool { return tabA.role("left-inc") != oldLeftInc }, "remounted A left gets a new button address")
	newLeftInc := tabA.role("left-inc")
	check.check(newLeftInc != oldLeftInc, "remounted left address differs from old one")

	if err := tabA.click(ctx, "left-inc"); err != nil {
		return fmt.Errorf("A new left-inc: %w", err)
	}
	check.waitValue(tabA, "left-value", "1", "new A left counter increments to 1")

	// --- The OLD button address must not reach the new instance. ---
	if err := tabA.sendRaw(ctx, oldLeftInc, 9001); err != nil {
		return fmt.Errorf("send stale old address: %w", err)
	}
	check.waitErrForSource(tabA, oldLeftInc, "stale old button address returns a recognizable detached error")
	time.Sleep(150 * time.Millisecond)
	check.check(tabA.value("left-value") == "1", "stale old address did not mutate the new left instance (got %q)", tabA.value("left-value"))

	// --- A's right side was never touched by the left remove/readd. ---
	check.check(tabA.value("right-value") == "7", "A right stays 7 after left remount (got %q)", tabA.value("right-value"))
	for range 2 {
		if err := tabA.click(ctx, "right-inc"); err != nil {
			return fmt.Errorf("A right-inc after remount: %w", err)
		}
	}
	check.waitValue(tabA, "right-value", "9", "A right reaches 9")
	check.check(tabA.role("remove-right") != "", "A right remove address still present")

	// --- Final cross-connection isolation. ---
	check.check(tabB.value("left-value") == "3", "B left still 3 at end (got %q)", tabB.value("left-value"))
	check.check(tabB.value("right-value") == "5", "B right still 5 at end (got %q)", tabB.value("right-value"))
	check.check(tabB.role("left-inc") == bLeftAddr && tabB.role("right-inc") == bRightAddr, "B addresses still unchanged at end")
	check.check(len(tabB.errs()) == 0, "B received no error frames (got %v)", tabB.errs())

	// The other connection is still live after all of A's churn.
	if err := tabB.click(ctx, "left-inc"); err != nil {
		return fmt.Errorf("B left-inc liveness: %w", err)
	}
	check.waitValue(tabB, "left-value", "4", "B left still responds and reaches 4")

	if len(check.failures) > 0 {
		for _, f := range check.failures {
			fmt.Println("ASSERT FAIL:", f)
		}
		return fmt.Errorf("%d self-test assertion(s) failed", len(check.failures))
	}
	fmt.Printf("[self-test] A: left=1 right=9 (remounted left isolated from old address); B: left=4 right=5 (independent connection)\n")
	return nil
}

type selfCheck struct{ failures []string }

func (c *selfCheck) check(cond bool, format string, args ...any) {
	c.report(cond, fmt.Sprintf(format, args...))
}

// report records an already-formatted assertion result.
func (c *selfCheck) report(cond bool, text string) {
	if cond {
		fmt.Printf("[self-test] PASS: %s\n", text)
		return
	}
	c.failures = append(c.failures, text)
	fmt.Printf("[self-test] FAIL: %s\n", text)
}

func (c *selfCheck) waitValue(t *selfTestTab, testID, want, msg string) {
	c.waitUntil(8*time.Second, func() bool { return t.value(testID) == want }, msg+fmt.Sprintf(" (last=%q)", t.value(testID)))
}

func (c *selfCheck) waitRole(t *selfTestTab, role, msg string) {
	c.waitUntil(8*time.Second, func() bool { return t.role(role) != "" }, msg)
}

func (c *selfCheck) waitErrForSource(t *selfTestTab, sourceAddr, msg string) {
	c.waitUntil(8*time.Second, func() bool {
		for _, e := range t.errs() {
			if strings.Contains(e, sourceAddr) {
				return true
			}
		}
		return false
	}, msg)
}

func (c *selfCheck) waitUntil(timeout time.Duration, fn func() bool, msg string) {
	deadline := time.Now().Add(timeout)
	for time.Now().Before(deadline) {
		if fn() {
			c.report(true, msg)
			return
		}
		time.Sleep(20 * time.Millisecond)
	}
	c.report(false, msg)
}

// startSelfTestServer binds a loopback port and serves the demo.
func startSelfTestServer(ctx context.Context) (string, func(), error) {
	ln, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		return "", nil, err
	}
	router := page.NewScopedRouter()
	handler := NewDemoHandler(router, &DemoStats{Cleanups: map[string]int64{}})
	engine := live.NewHttpHandler(ctx, handler)

	mux := http.NewServeMux()
	mux.Handle("/live.js", live.Javascript{})
	mux.Handle("/live.js.map", live.JavascriptMap{})
	mux.Handle("/", engine)

	srv := &http.Server{Handler: mux, ReadHeaderTimeout: 10 * time.Second}
	go func() { _ = srv.Serve(ln) }()

	base := "http://" + ln.Addr().String()
	closeFn := func() {
		shutdownCtx, cancel := context.WithTimeout(context.Background(), 2*time.Second)
		defer cancel()
		_ = srv.Shutdown(shutdownCtx)
		_ = ln.Close()
	}
	return base, closeFn, nil
}

// selfTestTab is one browser-like client: an HTTP GET for the initial HTML and
// a WebSocket connection with a background reader that tracks the latest
// role->address and testid->value maps found in the initial HTML and patches.
type selfTestTab struct {
	name   string
	ctx    context.Context
	conn   *websocket.Conn
	client *http.Client

	mu      sync.Mutex
	roles   map[string]string
	values  map[string]string
	errList []string

	ackMu     sync.Mutex
	pending   map[int]chan struct{}
	nextID    int
	connected chan struct{}
	readDone  chan struct{}
}

func dialSelfTestTab(ctx context.Context, base, name string) (*selfTestTab, error) {
	jar, err := cookiejar.New(nil)
	if err != nil {
		return nil, err
	}
	client := &http.Client{Jar: jar, Timeout: 10 * time.Second}

	getReq, err := http.NewRequestWithContext(ctx, http.MethodGet, base+"/", nil)
	if err != nil {
		return nil, err
	}
	resp, err := client.Do(getReq)
	if err != nil {
		return nil, fmt.Errorf("GET /: %w", err)
	}
	body, err := io.ReadAll(resp.Body)
	_ = resp.Body.Close()
	if err != nil {
		return nil, err
	}
	if resp.StatusCode != http.StatusOK {
		return nil, fmt.Errorf("GET / status %d: %s", resp.StatusCode, string(body))
	}

	psid := ""
	for _, c := range resp.Cookies() {
		if c.Name == "_psid" {
			psid = c.Value
		}
	}
	if psid == "" {
		return nil, fmt.Errorf("missing _psid cookie in GET response")
	}

	wsURL := "ws" + strings.TrimPrefix(base, "http") + "/?_psid=" + url.QueryEscape(psid)
	conn, _, err := websocket.Dial(ctx, wsURL, nil)
	if err != nil {
		return nil, fmt.Errorf("websocket dial %s: %w", wsURL, err)
	}
	conn.SetReadLimit(1 << 20)

	t := &selfTestTab{
		name:      name,
		ctx:       ctx,
		conn:      conn,
		client:    client,
		roles:     map[string]string{},
		values:    map[string]string{},
		pending:   map[int]chan struct{}{},
		connected: make(chan struct{}),
		readDone:  make(chan struct{}),
	}
	scanHTMLInto(string(body), t)
	go t.readLoop()

	select {
	case <-t.connected:
	case <-time.After(10 * time.Second):
		_ = conn.CloseNow()
		return nil, fmt.Errorf("tab %s did not receive connect event", name)
	case <-ctx.Done():
		return nil, ctx.Err()
	}
	return t, nil
}

func (t *selfTestTab) readLoop() {
	defer close(t.readDone)
	for {
		_, data, err := t.conn.Read(t.ctx)
		if err != nil {
			return
		}
		var ev live.Event
		if err := json.Unmarshal(data, &ev); err != nil {
			continue
		}
		t.handleEvent(ev)
	}
}

func (t *selfTestTab) handleEvent(ev live.Event) {
	switch ev.T {
	case live.EventConnect:
		select {
		case <-t.connected:
		default:
			close(t.connected)
		}
	case live.EventAck:
		t.ackMu.Lock()
		ch := t.pending[ev.ID]
		delete(t.pending, ev.ID)
		t.ackMu.Unlock()
		if ch != nil {
			select {
			case ch <- struct{}{}:
			default:
			}
		}
	case live.EventError:
		var ee live.ErrorEvent
		if err := json.Unmarshal(ev.Data, &ee); err == nil {
			t.mu.Lock()
			t.errList = append(t.errList, ee.Err+" source="+ee.Source.T)
			t.mu.Unlock()
		}
	case live.EventPatch:
		var patches []struct {
			Anchor string `json:"Anchor"`
			Action int    `json:"Action"`
			HTML   string `json:"HTML"`
		}
		if err := json.Unmarshal(ev.Data, &patches); err != nil {
			return
		}
		for _, p := range patches {
			scanHTMLInto(p.HTML, t)
		}
	}
}

func (t *selfTestTab) click(ctx context.Context, role string) error {
	addr := t.role(role)
	if addr == "" {
		return fmt.Errorf("tab %s has no address for role %q", t.name, role)
	}
	t.ackMu.Lock()
	t.nextID++
	id := t.nextID
	ack := make(chan struct{}, 1)
	t.pending[id] = ack
	t.ackMu.Unlock()

	msg, _ := json.Marshal(live.Event{T: addr, ID: id})
	if err := t.conn.Write(ctx, websocket.MessageText, msg); err != nil {
		return fmt.Errorf("write %s: %w", role, err)
	}
	select {
	case <-ack:
		return nil
	case <-time.After(10 * time.Second):
		return fmt.Errorf("ack timeout for %s (addr=%s)", role, addr)
	case <-ctx.Done():
		return ctx.Err()
	}
}

func (t *selfTestTab) sendRaw(ctx context.Context, addr string, id int) error {
	msg, _ := json.Marshal(live.Event{T: addr, ID: id})
	return t.conn.Write(ctx, websocket.MessageText, msg)
}

func (t *selfTestTab) role(role string) string {
	t.mu.Lock()
	defer t.mu.Unlock()
	return t.roles[role]
}

func (t *selfTestTab) value(testID string) string {
	t.mu.Lock()
	defer t.mu.Unlock()
	return t.values[testID]
}

func (t *selfTestTab) errs() []string {
	t.mu.Lock()
	defer t.mu.Unlock()
	out := make([]string, len(t.errList))
	copy(out, t.errList)
	return out
}

func (t *selfTestTab) close() {
	_ = t.conn.Close(websocket.StatusNormalClosure, "self-test done")
	select {
	case <-t.readDone:
	case <-time.After(2 * time.Second):
		_ = t.conn.CloseNow()
	}
}

var (
	tagRe        = regexp.MustCompile(`<[^>]+>`)
	attrRe       = regexp.MustCompile(`([a-zA-Z_:][-a-zA-Z0-9_:.]*)\s*=\s*"([^"]*)"`)
	testIDTextRe = regexp.MustCompile(`data-testid="([^"]+)"[^>]*>([^<]*)`)
)

// scanHTMLInto extracts data-role -> live-click addresses and
// data-testid -> text values from an HTML fragment (initial page or patch).
func scanHTMLInto(html string, t *selfTestTab) {
	t.mu.Lock()
	defer t.mu.Unlock()
	for _, tag := range tagRe.FindAllString(html, -1) {
		attrs := map[string]string{}
		for _, m := range attrRe.FindAllStringSubmatch(tag, -1) {
			attrs[m[1]] = m[2]
		}
		if role := attrs["data-role"]; role != "" {
			if addr := attrs["live-click"]; addr != "" {
				t.roles[role] = addr
			}
		}
	}
	for _, m := range testIDTextRe.FindAllStringSubmatch(html, -1) {
		t.values[m[1]] = m[2]
	}
}
