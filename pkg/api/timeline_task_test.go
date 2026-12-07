package api

import (
	"encoding/json"
	"fmt"
	"net/http/httptest"
	"net/url"
	"strconv"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/gin-gonic/gin"

	"github.com/sosedoff/pgweb/pkg/client"
	"github.com/sosedoff/pgweb/pkg/command"
	"github.com/sosedoff/pgweb/task_support/pgfixture"
	"github.com/sosedoff/pgweb/task_support/taskcheck"
)

// ---------------------------------------------------------------------------
// Programmable fixture model: a minimal state machine on top of pgfixture.
// It is not a SQL engine; it models exactly the statements the timeline
// feature uses, including transaction status bytes and savepoint semantics.
// ---------------------------------------------------------------------------

type miniSlowGate struct {
	entered    chan struct{}
	release    chan struct{}
	cancel     chan struct{}
	cancelOnce sync.Once
}

type miniConn struct {
	inTx       bool
	failed     bool
	work       []string
	savepoints map[string][]string
	spOrder    []string
	slow       *miniSlowGate
}

func (cs *miniConn) state() byte {
	if cs.inTx {
		if cs.failed {
			return 'E'
		}
		return 'T'
	}
	return 'I'
}

type miniDB struct {
	mu        sync.Mutex
	committed []string
	conns     map[int32]*miniConn
	cancels   []int32
	slowGates chan *miniSlowGate
}

func newMiniDB() *miniDB {
	return &miniDB{
		conns:     map[int32]*miniConn{},
		slowGates: make(chan *miniSlowGate, 8),
	}
}

func errReply(code, msg string, cs *miniConn) pgfixture.Reply {
	return pgfixture.Reply{ErrorCode: code, ErrorMessage: msg, State: cs.state()}
}

func (m *miniDB) connState(id int32) *miniConn {
	cs := m.conns[id]
	if cs == nil {
		cs = &miniConn{savepoints: map[string][]string{}}
		m.conns[id] = cs
	}
	return cs
}

func (m *miniDB) handle(conn *pgfixture.Conn, q string) pgfixture.Reply {
	sqlText := strings.TrimSpace(q)
	upper := strings.ToUpper(sqlText)

	m.mu.Lock()
	cs := m.connState(conn.ID)
	m.mu.Unlock()

	// Transaction control is always allowed, even in a failed transaction.
	switch {
	case sqlText == "" || sqlText == ";":
		return pgfixture.Reply{State: cs.state()}

	case strings.HasPrefix(upper, "BEGIN") || strings.HasPrefix(upper, "START TRANSACTION"):
		m.mu.Lock()
		defer m.mu.Unlock()
		cs.inTx = true
		cs.failed = false
		cs.work = append([]string(nil), m.committed...)
		cs.savepoints = map[string][]string{}
		cs.spOrder = nil
		return pgfixture.Reply{Tag: "BEGIN", State: 'T'}

	case upper == "COMMIT" || upper == "END":
		m.mu.Lock()
		defer m.mu.Unlock()
		if cs.inTx && !cs.failed {
			m.committed = append([]string(nil), cs.work...)
		}
		cs.inTx = false
		cs.failed = false
		cs.savepoints = map[string][]string{}
		cs.spOrder = nil
		return pgfixture.Reply{Tag: "COMMIT", State: 'I'}

	case upper == "ROLLBACK" || upper == "ABORT":
		m.mu.Lock()
		defer m.mu.Unlock()
		cs.inTx = false
		cs.failed = false
		cs.savepoints = map[string][]string{}
		cs.spOrder = nil
		return pgfixture.Reply{Tag: "ROLLBACK", State: 'I'}

	case strings.HasPrefix(upper, "SAVEPOINT "):
		name := strings.TrimSpace(sqlText[len("SAVEPOINT "):])
		m.mu.Lock()
		defer m.mu.Unlock()
		if cs.failed {
			return errReply("25P02", "current transaction is aborted, commands ignored until end of transaction block", cs)
		}
		cs.savepoints[name] = append([]string(nil), cs.work...)
		cs.spOrder = append(cs.spOrder, name)
		return pgfixture.Reply{Tag: "SAVEPOINT", State: cs.state()}

	case strings.HasPrefix(upper, "ROLLBACK TO SAVEPOINT "):
		name := strings.TrimSpace(sqlText[len("ROLLBACK TO SAVEPOINT "):])
		m.mu.Lock()
		defer m.mu.Unlock()
		snap, ok := cs.savepoints[name]
		if !ok {
			cs.failed = cs.inTx
			return errReply("3B001", fmt.Sprintf("savepoint %q does not exist", name), cs)
		}
		cs.work = append([]string(nil), snap...)
		// Savepoints created after the target are destroyed, the target
		// itself is kept, mirroring PostgreSQL behavior.
		for i, n := range cs.spOrder {
			if n == name {
				for _, later := range cs.spOrder[i+1:] {
					delete(cs.savepoints, later)
				}
				cs.spOrder = cs.spOrder[:i+1]
				break
			}
		}
		cs.failed = false
		return pgfixture.Reply{Tag: "ROLLBACK", State: cs.state()}
	}

	// Everything below is rejected while the transaction is aborted.
	m.mu.Lock()
	failed := cs.failed
	m.mu.Unlock()
	if failed {
		return errReply("25P02", "current transaction is aborted, commands ignored until end of transaction block", cs)
	}

	switch {
	case upper == "SELECT VERSION()":
		return pgfixture.Reply{
			Columns: []pgfixture.Column{{Name: "version", OID: 25}},
			Rows:    [][]string{{"PostgreSQL 15.0 (pgfixture)"}},
			State:   cs.state(),
		}

	case upper == "SELECT PG_BACKEND_PID()":
		return pgfixture.Reply{
			Columns: []pgfixture.Column{{Name: "pg_backend_pid", OID: 23}},
			Rows:    [][]string{{strconv.Itoa(int(conn.ID))}},
			State:   cs.state(),
		}

	case strings.HasPrefix(upper, "SELECT PG_CANCEL_BACKEND("):
		inner := sqlText[len("SELECT pg_cancel_backend("):]
		inner = strings.TrimSuffix(inner, ")")
		pid, _ := strconv.Atoi(strings.TrimSpace(inner))

		m.mu.Lock()
		m.cancels = append(m.cancels, int32(pid))
		target := m.conns[int32(pid)]
		var gate *miniSlowGate
		if target != nil {
			gate = target.slow
		}
		m.mu.Unlock()

		result := "f"
		if gate != nil {
			gate.cancelOnce.Do(func() { close(gate.cancel) })
			result = "t"
		}
		return pgfixture.Reply{
			Columns: []pgfixture.Column{{Name: "pg_cancel_backend", OID: 16}},
			Rows:    [][]string{{result}},
			State:   cs.state(),
		}

	case upper == "SELECT SLOW_QUERY()":
		gate := &miniSlowGate{
			entered: make(chan struct{}),
			release: make(chan struct{}),
			cancel:  make(chan struct{}),
		}
		m.mu.Lock()
		cs.slow = gate
		m.mu.Unlock()
		m.slowGates <- gate
		close(gate.entered)

		select {
		case <-gate.release:
			m.mu.Lock()
			cs.slow = nil
			m.mu.Unlock()
			return pgfixture.Reply{
				Columns: []pgfixture.Column{{Name: "slow_query", OID: 25}},
				Rows:    [][]string{{"done"}},
				State:   cs.state(),
			}
		case <-gate.cancel:
			m.mu.Lock()
			cs.slow = nil
			if cs.inTx {
				cs.failed = true
			}
			state := cs.state()
			m.mu.Unlock()
			return pgfixture.Reply{
				ErrorCode:    "57014",
				ErrorMessage: "canceling statement due to user request",
				State:        state,
			}
		}

	case strings.HasPrefix(upper, "INSERT INTO ITEMS VALUES"):
		first := strings.Index(sqlText, "'")
		last := strings.LastIndex(sqlText, "'")
		if first < 0 || last <= first {
			return errReply("42601", "syntax error in INSERT", cs)
		}
		val := sqlText[first+1 : last]
		if val == "fail" {
			m.mu.Lock()
			cs.failed = cs.inTx
			m.mu.Unlock()
			return errReply("23505", "duplicate key value violates unique constraint \"items_pkey\"", cs)
		}
		m.mu.Lock()
		if cs.inTx {
			cs.work = append(cs.work, val)
		} else {
			m.committed = append(m.committed, val)
		}
		m.mu.Unlock()
		return pgfixture.Reply{Tag: "INSERT 0 1", State: cs.state()}

	case strings.HasPrefix(upper, "UPDATE ITEMS SET V="):
		// Form: UPDATE items SET v='new' WHERE v='old'
		parts := strings.Split(sqlText, "'")
		if len(parts) < 5 {
			return errReply("42601", "syntax error in UPDATE", cs)
		}
		newVal, oldVal := parts[1], parts[3]
		m.mu.Lock()
		target := m.committed
		if cs.inTx {
			target = cs.work
		}
		count := 0
		for i, v := range target {
			if v == oldVal {
				target[i] = newVal
				count++
			}
		}
		if cs.inTx {
			cs.work = target
		} else {
			m.committed = target
		}
		m.mu.Unlock()
		return pgfixture.Reply{Tag: fmt.Sprintf("UPDATE %d", count), State: cs.state()}

	case upper == "SELECT * FROM ITEMS":
		m.mu.Lock()
		items := m.committed
		if cs.inTx {
			items = cs.work
		}
		rows := [][]string{}
		for _, v := range items {
			rows = append(rows, []string{v})
		}
		m.mu.Unlock()
		return pgfixture.Reply{
			Columns: []pgfixture.Column{{Name: "v", OID: 25}},
			Rows:    rows,
			Tag:     fmt.Sprintf("SELECT %d", len(rows)),
			State:   cs.state(),
		}

	case upper == "SELECT COUNT(*) FROM ITEMS":
		m.mu.Lock()
		items := m.committed
		if cs.inTx {
			items = cs.work
		}
		n := len(items)
		m.mu.Unlock()
		return pgfixture.Reply{
			Columns: []pgfixture.Column{{Name: "count", OID: 20}},
			Rows:    [][]string{{strconv.Itoa(n)}},
			State:   cs.state(),
		}

	case strings.Contains(upper, "CURRENT_DATABASE"):
		return pgfixture.Reply{
			Columns: []pgfixture.Column{{Name: "current_database", OID: 25}},
			Rows:    [][]string{{"fixture"}},
			State:   cs.state(),
		}
	}

	m.mu.Lock()
	cs.failed = cs.inTx
	m.mu.Unlock()
	return errReply("42601", fmt.Sprintf("syntax error at or near %q", sqlText), cs)
}

func (m *miniDB) items() []string {
	m.mu.Lock()
	defer m.mu.Unlock()
	return append([]string(nil), m.committed...)
}

func (m *miniDB) savepoints(connID int32) []string {
	m.mu.Lock()
	defer m.mu.Unlock()
	cs := m.conns[connID]
	if cs == nil {
		return nil
	}
	return append([]string(nil), cs.spOrder...)
}

func (m *miniDB) cancelRequests() []int32 {
	m.mu.Lock()
	defer m.mu.Unlock()
	return append([]int32(nil), m.cancels...)
}

func (m *miniDB) nextGate(c *taskcheck.C, timeout time.Duration) *miniSlowGate {
	select {
	case g := <-m.slowGates:
		select {
		case <-g.entered:
		case <-time.After(timeout):
			c.Check(false, "slow query did not enter within %v", timeout)
		}
		return g
	case <-time.After(timeout):
		c.Check(false, "slow query did not start within %v", timeout)
		return &miniSlowGate{entered: make(chan struct{}), release: make(chan struct{}), cancel: make(chan struct{})}
	}
}

// ---------------------------------------------------------------------------
// HTTP test harness around the real gin routes.
// ---------------------------------------------------------------------------

type tlStep struct {
	ID     int            `json:"id"`
	SQL    string         `json:"sql"`
	Status string         `json:"status"`
	Error  string         `json:"error"`
	Result *client.Result `json:"result"`
}

type tlState struct {
	ID         string   `json:"id"`
	Status     string   `json:"status"`
	Reason     string   `json:"reason"`
	Generation uint64   `json:"generation"`
	Current    int      `json:"current_step"`
	Busy       bool     `json:"busy"`
	ExecID     uint64   `json:"exec_id"`
	Steps      []tlStep `json:"steps"`
}

type tlError struct {
	Error    string   `json:"error"`
	Timeline *tlState `json:"timeline"`
}

type timelineTestEnv struct {
	srv    timelineFixture
	model  *miniDB
	client *client.Client
	router *gin.Engine
}

// timelineFixture abstracts the test database peer so the scenarios can
// also run over in-memory transports in environments without TCP access.
// The default is the real pgfixture peer over TCP.
type timelineFixture interface {
	URL() string
	Queries() []pgfixture.Query
	Close()
}

var timelineFixtureStart = func(handler func(*pgfixture.Conn, string) pgfixture.Reply) (timelineFixture, error) {
	return pgfixture.Start(handler)
}

func newTimelineTestEnv(c *taskcheck.C) *timelineTestEnv {
	command.Opts.Sessions = false
	command.Opts.Prefix = ""
	command.Opts.ReadOnly = false
	command.Opts.QueryTimeout = 0

	model := newMiniDB()
	srv, err := timelineFixtureStart(model.handle)
	c.Check(err == nil, "fixture start: %v", err)
	if err != nil {
		return nil
	}

	cl, err := client.NewFromUrl(srv.URL(), nil)
	c.Check(err == nil, "client connect: %v", err)
	if err != nil {
		srv.Close()
		return nil
	}

	gin.SetMode(gin.TestMode)
	DbClient = cl
	DbSessions = nil
	DbTimelines = NewTimelineManager()

	router := gin.New()
	SetupRoutes(router)

	return &timelineTestEnv{srv: srv, model: model, client: cl, router: router}
}

func (e *timelineTestEnv) close() {
	if e.client != nil {
		e.client.Close()
	}
	if e.srv != nil {
		e.srv.Close()
	}
	DbClient = nil
	DbSessions = nil
	DbTimelines = NewTimelineManager()
}

func (e *timelineTestEnv) request(method, path string, form url.Values, sessionID string) (int, []byte) {
	var body *strings.Reader
	if form != nil {
		body = strings.NewReader(form.Encode())
	} else {
		body = strings.NewReader("")
	}

	req := httptest.NewRequest(method, path, body)
	req.Header.Set("Content-Type", "application/x-www-form-urlencoded")
	if sessionID != "" {
		req.Header.Set("x-session-id", sessionID)
	}

	w := httptest.NewRecorder()
	e.router.ServeHTTP(w, req)
	return w.Code, w.Body.Bytes()
}

func (e *timelineTestEnv) post(path string, form url.Values) (int, []byte) {
	return e.request("POST", path, form, "")
}

func (e *timelineTestEnv) get(path string) (int, []byte) {
	return e.request("GET", path, nil, "")
}

func decodeState(c *taskcheck.C, body []byte) *tlState {
	var st tlState
	if err := json.Unmarshal(body, &st); err != nil {
		c.Check(false, "decode timeline state: %v (%s)", err, body)
		return &tlState{}
	}
	return &st
}

func decodeError(c *taskcheck.C, body []byte) *tlError {
	var te tlError
	if err := json.Unmarshal(body, &te); err != nil {
		c.Check(false, "decode error response: %v (%s)", err, body)
		return &tlError{}
	}
	return &te
}

func (e *timelineTestEnv) begin(c *taskcheck.C) *tlState {
	code, body := e.post("/api/timeline/begin", nil)
	c.Check(code == 200, "begin status = %d, want 200 (%s)", code, body)
	return decodeState(c, body)
}

func (e *timelineTestEnv) exec(c *taskcheck.C, id, query string) (int, *tlState) {
	code, body := e.post("/api/timeline/exec", url.Values{
		"timeline_id": {id},
		"query":       {query},
	})
	if code != 200 {
		return code, nil
	}
	return code, decodeState(c, body)
}

func (e *timelineTestEnv) execOK(c *taskcheck.C, id, query string, wantSteps int) *tlState {
	code, st := e.exec(c, id, query)
	c.Check(code == 200, "exec %q status = %d, want 200", query, code)
	if st == nil {
		c.Check(false, "exec %q returned no timeline state", query)
		return &tlState{}
	}
	c.Check(st.Status == "active", "timeline active after %q, got %q", query, st.Status)
	c.Check(len(st.Steps) == wantSteps, "steps count after %q = %d, want %d", query, len(st.Steps), wantSteps)
	if len(st.Steps) == 0 {
		return st
	}
	last := st.Steps[len(st.Steps)-1]
	c.Check(last.Status == "ok", "last step status after %q = %q, want ok (%s)", query, last.Status, last.Error)
	return st
}

func (e *timelineTestEnv) rollback(c *taskcheck.C, id string, step int) (int, *tlState) {
	code, body := e.post("/api/timeline/rollback", url.Values{
		"timeline_id": {id},
		"step":        {strconv.Itoa(step)},
	})
	if code != 200 {
		return code, nil
	}
	return code, decodeState(c, body)
}

func (e *timelineTestEnv) commit(c *taskcheck.C, id string) (int, *tlState) {
	code, body := e.post("/api/timeline/commit", url.Values{"timeline_id": {id}})
	if code != 200 {
		return code, nil
	}
	return code, decodeState(c, body)
}

func (e *timelineTestEnv) abort(c *taskcheck.C, id string) (int, *tlState) {
	code, body := e.post("/api/timeline/abort", url.Values{"timeline_id": {id}})
	if code != 200 {
		return code, nil
	}
	return code, decodeState(c, body)
}

func (e *timelineTestEnv) stop(c *taskcheck.C, id string, execID uint64) (int, []byte) {
	return e.post("/api/timeline/stop", url.Values{
		"timeline_id": {id},
		"exec_id":     {strconv.FormatUint(execID, 10)},
	})
}

// connOfSQL finds the first connection that executed a statement with the
// given prefix. Connection IDs start at 1; 0 means not found.
func (e *timelineTestEnv) connOfSQL(prefix string) int32 {
	for _, q := range e.srv.Queries() {
		if strings.HasPrefix(q.SQL, prefix) {
			return q.ConnID
		}
	}
	return 0
}

func (e *timelineTestEnv) queriesOnConn(connID int32) []string {
	out := []string{}
	for _, q := range e.srv.Queries() {
		if q.ConnID == connID {
			out = append(out, q.SQL)
		}
	}
	return out
}

// txWire returns the statements executed on the transaction connection
// starting from BEGIN.
func (e *timelineTestEnv) txWire(connID int32) []string {
	all := e.queriesOnConn(connID)
	for i, q := range all {
		if strings.HasPrefix(q, "BEGIN") {
			return all[i:]
		}
	}
	return all
}

func stepStatuses(st *tlState) []string {
	out := []string{}
	for _, s := range st.Steps {
		out = append(out, s.Status)
	}
	return out
}

func joinLines(lines []string) string { return strings.Join(lines, " | ") }

// ---------------------------------------------------------------------------
// TestTimelineSteps: savepoint effects, error recovery, rollback semantics.
// ---------------------------------------------------------------------------

func TestTimelineSteps(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		env := newTimelineTestEnv(c)
		if env == nil {
			return
		}
		defer env.close()

		// Begin establishes step 0 on a single transaction connection.
		st := env.begin(c)
		c.Check(st.ID != "", "timeline id assigned")
		c.Check(st.Status == "active", "timeline active, got %q", st.Status)
		c.Check(len(st.Steps) == 1 && st.Steps[0].ID == 0 && st.Steps[0].Status == "ok",
			"step 0 node present: %+v", st.Steps)
		c.Check(st.Current == 0, "current step = %d, want 0", st.Current)
		c.Check(!st.Busy, "timeline not busy after begin")

		txConn := env.connOfSQL("BEGIN")
		c.Check(txConn != 0, "transaction begin recorded on the wire")
		c.Check(fmt.Sprint(env.model.savepoints(txConn)) == "[pgweb_tl_step_0]",
			"savepoints after begin = %v", env.model.savepoints(txConn))

		// A second begin while active is a conflict.
		code, body := env.post("/api/timeline/begin", nil)
		c.Check(code == 409, "second begin = %d, want 409", code)
		c.Check(decodeError(c, body).Timeline != nil, "conflict carries timeline state")

		// A step with a stale timeline identity is rejected.
		code, body = env.post("/api/timeline/exec", url.Values{
			"timeline_id": {"stale-id"},
			"query":       {"SELECT 1"},
		})
		c.Check(code == 409, "stale exec = %d, want 409", code)
		c.Check(decodeError(c, body).Timeline != nil && decodeError(c, body).Timeline.ID == st.ID,
			"stale conflict carries current timeline")

		// Step 1 and 2: two successful inserts form kept nodes.
		st = env.execOK(c, st.ID, "INSERT INTO items VALUES ('a')", 2)
		c.Check(st.Current == 1, "current = %d, want 1", st.Current)
		st = env.execOK(c, st.ID, "INSERT INTO items VALUES ('b')", 3)
		c.Check(st.Current == 2, "current = %d, want 2", st.Current)

		// Step 3 sees the uncommitted changes of earlier steps.
		st = env.execOK(c, st.ID, "SELECT * FROM items", 4)
		res := st.Steps[3].Result
		c.Check(res != nil && len(res.Rows) == 2, "step 3 sees 2 rows, got %+v", res)
		if res != nil && len(res.Rows) == 2 {
			c.Check(res.Rows[0][0] == "a" && res.Rows[1][0] == "b", "step 3 rows = %v", res.Rows)
		}

		// Step 4: UPDATE reports affected rows.
		st = env.execOK(c, st.ID, "UPDATE items SET v='B' WHERE v='b'", 5)
		res = st.Steps[4].Result
		c.Check(res != nil && len(res.Rows) == 1 && fmt.Sprint(res.Rows[0][0]) == "1",
			"step 4 affected rows = %+v", res)

		// Step 5 fails: only this step is undone, earlier steps survive.
		code, st = env.exec(c, st.ID, "INSERT INTO items VALUES ('fail')")
		c.Check(code == 200, "failing step status = %d, want 200", code)
		c.Check(len(st.Steps) == 6 && st.Steps[5].Status == "error",
			"step 5 marked error: %v", stepStatuses(st))
		c.Check(st.Steps[5].Error != "", "step 5 carries error message")
		c.Check(st.Current == 4, "current stays at 4 after error, got %d", st.Current)
		c.Check(st.Status == "active", "timeline still active after step error")

		// Step 6 proves the transaction recovered: earlier changes queryable.
		st = env.execOK(c, st.ID, "SELECT COUNT(*) FROM items", 7)
		res = st.Steps[6].Result
		c.Check(res != nil && fmt.Sprint(res.Rows[0][0]) == "2",
			"count after error recovery = %+v", res)

		// Rolling back to a missing or non-kept step is rejected.
		code, _ = env.rollback(c, st.ID, 99)
		c.Check(code == 400, "rollback to 99 = %d, want 400", code)
		code, _ = env.rollback(c, st.ID, 5)
		c.Check(code == 400, "rollback to error step = %d, want 400", code)

		// Roll back to step 1: later kept nodes become invalid.
		code, st = env.rollback(c, st.ID, 1)
		c.Check(code == 200, "rollback to 1 = %d, want 200", code)
		c.Check(st.Current == 1, "current = %d, want 1", st.Current)
		want := []string{"ok", "ok", "invalid", "invalid", "invalid", "error", "invalid"}
		c.Check(fmt.Sprint(stepStatuses(st)) == fmt.Sprint(want),
			"statuses after rollback = %v, want %v", stepStatuses(st), want)
		c.Check(fmt.Sprint(env.model.savepoints(txConn)) == "[pgweb_tl_step_0 pgweb_tl_step_1]",
			"savepoints after rollback = %v", env.model.savepoints(txConn))

		// The database kept only the first step's changes.
		st = env.execOK(c, st.ID, "SELECT * FROM items", 8)
		res = st.Steps[7].Result
		c.Check(res != nil && len(res.Rows) == 1 && res.Rows[0][0] == "a",
			"rows after rollback = %+v", res)

		// A new step continues from the rollback point; discarded successors
		// stay invalid and are not restored.
		st = env.execOK(c, st.ID, "INSERT INTO items VALUES ('c')", 9)
		c.Check(st.Steps[8].Status == "ok" && st.Current == 8,
			"new step 8 ok, current = %d", st.Current)
		c.Check(st.Steps[2].Status == "invalid" && st.Steps[3].Status == "invalid",
			"discarded successors stay invalid: %v", stepStatuses(st))

		// Commit persists exactly the kept prefix.
		code, st = env.commit(c, st.ID)
		c.Check(code == 200, "commit = %d, want 200", code)
		c.Check(st.Status == "committed", "status = %q, want committed", st.Status)
		c.Check(fmt.Sprint(env.model.items()) == "[a c]", "committed items = %v", env.model.items())

		// The committed data is visible through the regular query endpoint.
		code, body = env.post("/api/query", url.Values{"query": {"SELECT * FROM items"}})
		c.Check(code == 200, "regular query = %d, want 200", code)
		var qr client.Result
		err := json.Unmarshal(body, &qr)
		c.Check(err == nil, "decode query result: %v", err)
		if err == nil {
			c.Check(len(qr.Rows) == 2 && qr.Rows[0][0] == "a" && qr.Rows[1][0] == "c",
				"committed rows via /api/query = %v", qr.Rows)
		}

		// The whole transaction ran on one dedicated connection. The
		// connection may be reused by the pool after COMMIT, so compare the
		// transaction prefix of the wire log.
		wantWire := []string{
			"BEGIN READ WRITE",
			"SAVEPOINT pgweb_tl_step_0",
			"SELECT pg_backend_pid()",
			"INSERT INTO items VALUES ('a')",
			"SAVEPOINT pgweb_tl_step_1",
			"INSERT INTO items VALUES ('b')",
			"SAVEPOINT pgweb_tl_step_2",
			"SELECT * FROM items",
			"SAVEPOINT pgweb_tl_step_3",
			"UPDATE items SET v='B' WHERE v='b'",
			"SAVEPOINT pgweb_tl_step_4",
			"INSERT INTO items VALUES ('fail')",
			"ROLLBACK TO SAVEPOINT pgweb_tl_step_4",
			"SELECT COUNT(*) FROM items",
			"SAVEPOINT pgweb_tl_step_6",
			"ROLLBACK TO SAVEPOINT pgweb_tl_step_1",
			"SELECT * FROM items",
			"SAVEPOINT pgweb_tl_step_7",
			"INSERT INTO items VALUES ('c')",
			"SAVEPOINT pgweb_tl_step_8",
			"COMMIT",
		}
		wire := env.txWire(txConn)
		prefixOK := len(wire) >= len(wantWire) && fmt.Sprint(wire[:len(wantWire)]) == fmt.Sprint(wantWire)
		c.Check(prefixOK, "tx wire =\n%s\nwant prefix:\n%s", joinLines(wire), joinLines(wantWire))

		// Manual transaction control is not supported inside a timeline.
		st = env.begin(c)
		c.Check(st.Status == "active", "second timeline active")
		for _, q := range []string{"BEGIN", "COMMIT", "ROLLBACK", "SAVEPOINT mine", "START TRANSACTION"} {
			code, body = env.post("/api/timeline/exec", url.Values{
				"timeline_id": {st.ID},
				"query":       {q},
			})
			c.Check(code == 400, "tx-control %q = %d, want 400", q, code)
			c.Check(strings.Contains(decodeError(c, body).Error, "transaction control"),
				"tx-control %q error mentions transaction control: %s", q, body)
		}
		c.Check(fmt.Sprint(env.model.savepoints(env.connOfSQL("BEGIN"))) != "[mine]",
			"manual savepoint never reached the database")

		code, st = env.abort(c, st.ID)
		c.Check(code == 200 && st.Status == "rolled_back", "abort = %d %q", code, st.Status)
	})
}

// ---------------------------------------------------------------------------
// TestTimelineCancel: stopping a running step, busy states, stale stops.
// ---------------------------------------------------------------------------

func TestTimelineCancel(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		env := newTimelineTestEnv(c)
		if env == nil {
			return
		}
		defer env.close()

		st := env.begin(c)
		st = env.execOK(c, st.ID, "INSERT INTO items VALUES ('a')", 2)
		tlID := st.ID
		txConn := env.connOfSQL("BEGIN")
		c.Check(txConn != 0, "tx connection recorded")

		// Start a slow step in the background.
		type httpResult struct {
			code int
			body []byte
		}
		execDone := make(chan httpResult, 1)
		go func() {
			code, body := env.post("/api/timeline/exec", url.Values{
				"timeline_id": {tlID},
				"query":       {"SELECT slow_query()"},
			})
			execDone <- httpResult{code, body}
		}()
		gate := env.model.nextGate(c, 5*time.Second)

		// While the step runs, every timeline mutation reports busy.
		for _, tc := range []struct {
			name string
			call func() (int, []byte)
		}{
			{"exec", func() (int, []byte) {
				return env.post("/api/timeline/exec", url.Values{"timeline_id": {tlID}, "query": {"SELECT 1"}})
			}},
			{"rollback", func() (int, []byte) {
				return env.post("/api/timeline/rollback", url.Values{"timeline_id": {tlID}, "step": {"1"}})
			}},
			{"commit", func() (int, []byte) {
				return env.post("/api/timeline/commit", url.Values{"timeline_id": {tlID}})
			}},
			{"abort", func() (int, []byte) {
				return env.post("/api/timeline/abort", url.Values{"timeline_id": {tlID}})
			}},
			{"begin", func() (int, []byte) {
				return env.post("/api/timeline/begin", nil)
			}},
		} {
			code, body := tc.call()
			c.Check(code == 409, "%s during execution = %d, want 409 (%s)", tc.name, code, body)
			te := decodeError(c, body)
			c.Check(te.Timeline != nil && te.Timeline.Busy, "%s conflict reports busy state", tc.name)
		}

		// The timeline reports the running execution identity. The insert
		// was execution 1, so the slow step is execution 2.
		code, body := env.get("/api/timeline")
		c.Check(code == 200, "get timeline = %d", code)
		st = decodeState(c, body)
		c.Check(st.Busy && st.ExecID == 2, "busy with exec_id 2: %+v", st)

		// A stop request for the wrong execution must not cancel anything.
		code, body = env.stop(c, tlID, 99)
		c.Check(code == 409, "stale stop = %d, want 409", code)
		c.Check(len(env.model.cancelRequests()) == 0, "stale stop sent no cancel: %v", env.model.cancelRequests())
		select {
		case <-gate.cancel:
			c.Check(false, "stale stop cancelled the running step")
		case <-time.After(150 * time.Millisecond):
		}

		// Stop the current step: the database confirms the undo before the
		// request returns, and earlier steps are preserved.
		code, body = env.stop(c, tlID, 2)
		c.Check(code == 200, "stop = %d, want 200 (%s)", code, body)
		st = decodeState(c, body)
		c.Check(!st.Busy, "timeline idle after stop")
		c.Check(len(st.Steps) == 3 && st.Steps[2].Status == "canceled",
			"step 2 canceled: %v", stepStatuses(st))
		c.Check(st.Current == 1, "current = %d, want 1 after stop", st.Current)
		c.Check(fmt.Sprint(env.model.cancelRequests()) == fmt.Sprint([]int32{txConn}),
			"cancel targeted the tx backend: %v vs %d", env.model.cancelRequests(), txConn)

		select {
		case r := <-execDone:
			c.Check(r.code == 200, "stopped exec request = %d", r.code)
			est := decodeState(c, r.body)
			c.Check(len(est.Steps) == 3 && est.Steps[2].Status == "canceled",
				"exec response marks canceled step: %v", stepStatuses(est))
		case <-time.After(5 * time.Second):
			c.Check(false, "stopped execution did not finish")
		}

		// The cancel query ran on a different connection than the timeline.
		cancelConn := env.connOfSQL("SELECT pg_cancel_backend")
		c.Check(cancelConn != 0 && cancelConn != txConn,
			"cancel used pooled connection %d, tx is %d", cancelConn, txConn)

		// The stopped step was rolled back on the timeline connection.
		c.Check(containsStr(env.queriesOnConn(txConn), "ROLLBACK TO SAVEPOINT pgweb_tl_step_1"),
			"tx conn rolled the stopped step back: %v", env.queriesOnConn(txConn))

		// Earlier steps are still queryable and committable.
		st = env.execOK(c, tlID, "SELECT * FROM items", 4)
		res := st.Steps[3].Result
		c.Check(res != nil && len(res.Rows) == 1 && res.Rows[0][0] == "a",
			"previous step intact after stop: %+v", res)

		// Start a second slow step; a stale stop for the first execution
		// must not cancel the new one.
		go func() {
			code, body := env.post("/api/timeline/exec", url.Values{
				"timeline_id": {tlID},
				"query":       {"SELECT slow_query()"},
			})
			execDone <- httpResult{code, body}
		}()
		gate2 := env.model.nextGate(c, 5*time.Second)

		// The select above was execution 3, so this slow step is execution 4.
		code, body = env.get("/api/timeline")
		c.Check(code == 200, "get timeline = %d", code)
		st = decodeState(c, body)
		c.Check(st.Busy && st.ExecID == 4, "second execution has exec_id 4: %+v", st)

		code, _ = env.stop(c, tlID, 2)
		c.Check(code == 409, "stale stop for exec 2 = %d, want 409", code)
		c.Check(len(env.model.cancelRequests()) == 1, "no new cancel sent: %v", env.model.cancelRequests())
		select {
		case <-gate2.cancel:
			c.Check(false, "stale stop cancelled the new execution")
		case <-time.After(150 * time.Millisecond):
		}

		// The new execution finishes normally once released.
		close(gate2.release)
		select {
		case r := <-execDone:
			c.Check(r.code == 200, "second exec = %d", r.code)
			est := decodeState(c, r.body)
			c.Check(len(est.Steps) == 5 && est.Steps[4].Status == "ok",
				"second slow step completed: %v", stepStatuses(est))
		case <-time.After(5 * time.Second):
			c.Check(false, "released execution did not finish")
		}

		// A stop arriving after the execution ended cancels nothing.
		code, _ = env.stop(c, tlID, 4)
		c.Check(code == 409, "late stop = %d, want 409", code)
		c.Check(len(env.model.cancelRequests()) == 1, "late stop sent no cancel: %v", env.model.cancelRequests())

		// Full rollback ends the timeline.
		code, st = env.abort(c, tlID)
		c.Check(code == 200 && st.Status == "rolled_back", "abort = %d %q", code, st.Status)
		c.Check(containsStr(env.queriesOnConn(txConn), "ROLLBACK"),
			"tx conn rolled back: %v", env.queriesOnConn(txConn))
		c.Check(len(env.model.items()) == 0, "nothing committed, got %v", env.model.items())
	})
}

// ---------------------------------------------------------------------------
// TestTimelineSession: disconnect, switchdb, session cleanup, broken conn.
// ---------------------------------------------------------------------------

func TestTimelineSession(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		testSessionDisconnect(c)
		testSessionDisconnectBusy(c)
		testSessionSwitchDb(c)
		testSessionManagerCleanup(c)
		testSessionBrokenConnection(c)
	})
}

// Disconnect terminates the timeline and rolls the transaction back before
// releasing the connection.
func testSessionDisconnect(c *taskcheck.C) {
	env := newTimelineTestEnv(c)
	if env == nil {
		return
	}
	defer env.close()

	st := env.begin(c)
	st = env.execOK(c, st.ID, "INSERT INTO items VALUES ('x')", 2)
	txConn := env.connOfSQL("BEGIN")

	code, body := env.post("/api/disconnect", nil)
	c.Check(code == 200, "disconnect = %d (%s)", code, body)
	c.Check(containsStr(env.queriesOnConn(txConn), "ROLLBACK"),
		"tx rolled back before release: %v", env.queriesOnConn(txConn))
	c.Check(DbTimelines.Get("") == nil, "timeline removed after disconnect")
	c.Check(DbClient == nil, "client released after disconnect")
	c.Check(len(env.model.items()) == 0, "uncommitted changes discarded, got %v", env.model.items())
}

// Disconnecting while a step runs cancels the step, waits for the undo,
// rolls back, and only then releases the connection.
func testSessionDisconnectBusy(c *taskcheck.C) {
	env := newTimelineTestEnv(c)
	if env == nil {
		return
	}
	defer env.close()

	st := env.begin(c)
	st = env.execOK(c, st.ID, "INSERT INTO items VALUES ('q')", 2)
	tlID := st.ID
	txConn := env.connOfSQL("BEGIN")

	type httpResult struct {
		code int
		body []byte
	}
	execDone := make(chan httpResult, 1)
	go func() {
		code, body := env.post("/api/timeline/exec", url.Values{
			"timeline_id": {tlID},
			"query":       {"SELECT slow_query()"},
		})
		execDone <- httpResult{code, body}
	}()
	env.model.nextGate(c, 5*time.Second)

	code, body := env.post("/api/disconnect", nil)
	c.Check(code == 200, "disconnect during execution = %d (%s)", code, body)

	select {
	case r := <-execDone:
		est := decodeState(c, r.body)
		c.Check(len(est.Steps) == 3 && est.Steps[2].Status == "canceled",
			"running step canceled by disconnect: %v", stepStatuses(est))
	case <-time.After(5 * time.Second):
		c.Check(false, "execution did not finish after disconnect")
	}

	c.Check(fmt.Sprint(env.model.cancelRequests()) == fmt.Sprint([]int32{txConn}),
		"disconnect cancelled the tx backend: %v", env.model.cancelRequests())
	c.Check(containsStr(env.queriesOnConn(txConn), "ROLLBACK"),
		"tx rolled back before release: %v", env.queriesOnConn(txConn))
	c.Check(DbTimelines.Get("") == nil, "timeline removed after disconnect")
	c.Check(DbClient == nil, "client released after disconnect")
	c.Check(len(env.model.items()) == 0, "nothing committed, got %v", env.model.items())
}

// Switching databases terminates the timeline on the old connection.
func testSessionSwitchDb(c *taskcheck.C) {
	env := newTimelineTestEnv(c)
	if env == nil {
		return
	}
	defer env.close()

	st := env.begin(c)
	st = env.execOK(c, st.ID, "INSERT INTO items VALUES ('s')", 2)
	txConn := env.connOfSQL("BEGIN")
	oldClient := DbClient

	code, body := env.post("/api/switchdb?db=other", nil)
	c.Check(code == 200, "switchdb = %d (%s)", code, body)
	c.Check(containsStr(env.queriesOnConn(txConn), "ROLLBACK"),
		"tx rolled back on switch: %v", env.queriesOnConn(txConn))
	c.Check(DbTimelines.Get("") == nil, "timeline removed after switchdb")
	c.Check(DbClient != nil && DbClient != oldClient, "client replaced after switchdb")
	c.Check(len(env.model.items()) == 0, "uncommitted changes discarded, got %v", env.model.items())
}

// Session cleanup (idle reaper or explicit remove) terminates the timeline.
func testSessionManagerCleanup(c *taskcheck.C) {
	env := newTimelineTestEnv(c)
	if env == nil {
		return
	}
	defer func() {
		command.Opts.Sessions = false
		DbSessions = nil
		env.close()
	}()

	command.Opts.Sessions = true
	DbSessions = NewSessionManager(nil)
	sid := "timeline-session"
	DbSessions.Add(sid, env.client)

	code, body := env.request("POST", "/api/timeline/begin", nil, sid)
	c.Check(code == 200, "session begin = %d (%s)", code, body)
	st := decodeState(c, body)

	code, body = env.request("POST", "/api/timeline/exec", url.Values{
		"timeline_id": {st.ID},
		"query":       {"INSERT INTO items VALUES ('y')"},
	}, sid)
	c.Check(code == 200, "session exec = %d (%s)", code, body)
	txConn := env.connOfSQL("BEGIN")

	// Simulate the session cleanup path.
	c.Check(DbSessions.Remove(sid), "session removed")
	c.Check(containsStr(env.queriesOnConn(txConn), "ROLLBACK"),
		"tx rolled back on session cleanup: %v", env.queriesOnConn(txConn))
	c.Check(DbTimelines.Get(sid) == nil, "timeline removed on session cleanup")
	c.Check(env.client.IsClosed(), "session connection released")
	c.Check(len(env.model.items()) == 0, "uncommitted changes discarded, got %v", env.model.items())
}

// A broken connection terminates the timeline; it must not look committable.
func testSessionBrokenConnection(c *taskcheck.C) {
	env := newTimelineTestEnv(c)
	if env == nil {
		return
	}
	defer env.close()

	st := env.begin(c)
	st = env.execOK(c, st.ID, "INSERT INTO items VALUES ('z')", 2)
	tlID := st.ID

	// Kill every connection to the database.
	env.srv.Close()

	code, st := env.exec(c, tlID, "INSERT INTO items VALUES ('w')")
	c.Check(code == 200, "exec on broken connection = %d", code)
	c.Check(st.Status == "terminated", "timeline terminated after connection loss, got %q", st.Status)
	c.Check(st.Reason != "", "termination carries a reason")

	code, body := env.get("/api/timeline")
	c.Check(code == 200, "get timeline = %d", code)
	st = decodeState(c, body)
	c.Check(st.Status == "terminated", "timeline stays terminated, got %q", st.Status)

	// A terminated timeline cannot be committed.
	code, body = env.post("/api/timeline/commit", url.Values{"timeline_id": {tlID}})
	c.Check(code == 409, "commit on terminated timeline = %d, want 409", code)
	c.Check(decodeError(c, body).Timeline != nil && decodeError(c, body).Timeline.Status == "terminated",
		"commit conflict shows terminated state")

	code, _ = env.abort(c, tlID)
	c.Check(code == 409, "abort on terminated timeline = %d, want 409", code)
	c.Check(len(env.model.items()) == 0, "nothing committed, got %v", env.model.items())
}

func containsStr(haystack []string, needle string) bool {
	for _, s := range haystack {
		if s == needle {
			return true
		}
	}
	return false
}
