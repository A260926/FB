package app

import (
	"encoding/json"
	"fmt"
	"io"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"taskapp/task_support/taskcheck"
)

func tcContains(xs []string, want string) bool {
	for _, x := range xs {
		if x == want {
			return true
		}
	}
	return false
}

// ---------------------------------------------------------------------------
// Test fixtures (all synthetic, human-constructed; no industry rules inferred)
// ---------------------------------------------------------------------------

// tradeoffFixture is the required "abandon a phase's local shortest path"
// case. Phase p1 has a 4-edge local-shortest pair {s_d1,s_d2,s_s1,s_s2}
// (total sequence cost 14 after p2) and a longer 6-edge corridor pair that
// reuses four edges of p2's routes (global optimum cost 10).
const tradeoffFixture = `{
  "provenance": "人工构造的公开合成输入-tradeoff",
  "voltage": 3.3,
  "nodes": [
    {"id":"C1","kind":"drive"},{"id":"C2","kind":"sense"},
    {"id":"A","kind":"junction"},{"id":"B","kind":"junction"},
    {"id":"U","kind":"junction"},{"id":"W","kind":"junction"},
    {"id":"V","kind":"junction"},{"id":"Z","kind":"junction"},
    {"id":"T1","kind":"terminal"},{"id":"T2","kind":"terminal"}
  ],
  "edges": [
    {"id":"s_d1","from":"C1","to":"A","minV":3.0,"maxV":3.6},
    {"id":"s_d2","from":"A","to":"T1","minV":3.0,"maxV":3.6},
    {"id":"s_s1","from":"C2","to":"B","minV":3.0,"maxV":3.6},
    {"id":"s_s2","from":"B","to":"T1","minV":3.0,"maxV":3.6},
    {"id":"c_d1","from":"C1","to":"U","minV":3.0,"maxV":3.6},
    {"id":"c_d2","from":"U","to":"W","minV":3.0,"maxV":3.6},
    {"id":"c_d3","from":"W","to":"T1","minV":3.0,"maxV":3.6},
    {"id":"p_d3","from":"W","to":"T2","minV":3.0,"maxV":3.6},
    {"id":"c_s1","from":"C2","to":"V","minV":3.0,"maxV":3.6},
    {"id":"c_s2","from":"V","to":"Z","minV":3.0,"maxV":3.6},
    {"id":"c_s3","from":"Z","to":"T1","minV":3.0,"maxV":3.6},
    {"id":"p_s3","from":"Z","to":"T2","minV":3.0,"maxV":3.6}
  ],
  "exclusiveGroups": [],
  "phases": [
    {"id":"p1","drive":"C1","sense":"C2","terminal":"T1"},
    {"id":"p2","drive":"C1","sense":"C2","terminal":"T2"}
  ]
}`

// lexFixture: one phase with four equal-size route-pair combinations; the
// mandated phase-order / drive-then-sense ID-sequence lex tie-break must pick
// drive [a1,a2] + sense [b1,b2].
const lexFixture = `{
  "provenance": "lex-tiebreak",
  "voltage": 3.3,
  "nodes": [
    {"id":"C1","kind":"drive"},{"id":"C2","kind":"sense"},
    {"id":"X","kind":"junction"},{"id":"Y","kind":"junction"},
    {"id":"Z","kind":"junction"},{"id":"W","kind":"junction"},
    {"id":"T","kind":"terminal"}
  ],
  "edges": [
    {"id":"a1","from":"C1","to":"X","minV":3.0,"maxV":3.6},
    {"id":"a2","from":"X","to":"T","minV":3.0,"maxV":3.6},
    {"id":"b1","from":"C2","to":"Y","minV":3.0,"maxV":3.6},
    {"id":"b2","from":"Y","to":"T","minV":3.0,"maxV":3.6},
    {"id":"c1","from":"C1","to":"Z","minV":3.0,"maxV":3.6},
    {"id":"c2","from":"Z","to":"T","minV":3.0,"maxV":3.6},
    {"id":"d1","from":"C2","to":"W","minV":3.0,"maxV":3.6},
    {"id":"d2","from":"W","to":"T","minV":3.0,"maxV":3.6}
  ],
  "exclusiveGroups": [],
  "phases": [{"id":"p","drive":"C1","sense":"C2","terminal":"T"}]
}`

// voltageOverrideFixture: root voltage 3.3; p1 overrides to 5.0 and uses a
// [4.5,5.5] interval; p2 keeps the root 3.3 on [3.0,3.6].
const voltageOverrideFixture = `{
  "provenance": "voltage-override",
  "voltage": 3.3,
  "nodes": [
    {"id":"C1","kind":"drive"},{"id":"C2","kind":"sense"},
    {"id":"X","kind":"junction"},{"id":"Y","kind":"junction"},
    {"id":"T1","kind":"terminal"},{"id":"T2","kind":"terminal"}
  ],
  "edges": [
    {"id":"h1","from":"C1","to":"X","minV":4.5,"maxV":5.5},
    {"id":"h2","from":"X","to":"T1","minV":4.5,"maxV":5.5},
    {"id":"h3","from":"C2","to":"Y","minV":4.5,"maxV":5.5},
    {"id":"h4","from":"Y","to":"T1","minV":4.5,"maxV":5.5},
    {"id":"l1","from":"C1","to":"X","minV":3.0,"maxV":3.6},
    {"id":"l2","from":"X","to":"T2","minV":3.0,"maxV":3.6},
    {"id":"l3","from":"C2","to":"Y","minV":3.0,"maxV":3.6},
    {"id":"l4","from":"Y","to":"T2","minV":3.0,"maxV":3.6}
  ],
  "exclusiveGroups": [],
  "phases": [
    {"id":"pHi","drive":"C1","sense":"C2","terminal":"T1","voltage":5.0},
    {"id":"pLo","drive":"C1","sense":"C2","terminal":"T2"}
  ]
}`

// directionFailureFixture: "ok" is feasible; "bad-dir" has its only route to
// T2 oriented backwards (rev1/rev2 point T2 -> junctions).
const directionFailureFixture = `{
  "provenance": "failure-direction",
  "voltage": 3.3,
  "nodes": [
    {"id":"C1","kind":"drive"},{"id":"C2","kind":"sense"},
    {"id":"X","kind":"junction"},{"id":"Y","kind":"junction"},
    {"id":"T1","kind":"terminal"},{"id":"T2","kind":"terminal"}
  ],
  "edges": [
    {"id":"r1","from":"C1","to":"X","minV":3.0,"maxV":3.6},
    {"id":"r2","from":"X","to":"T1","minV":3.0,"maxV":3.6},
    {"id":"r3","from":"C2","to":"Y","minV":3.0,"maxV":3.6},
    {"id":"r4","from":"Y","to":"T1","minV":3.0,"maxV":3.6},
    {"id":"rev1","from":"T2","to":"X","minV":3.0,"maxV":3.6},
    {"id":"rev2","from":"T2","to":"Y","minV":3.0,"maxV":3.6}
  ],
  "exclusiveGroups": [],
  "phases": [
    {"id":"ok","drive":"C1","sense":"C2","terminal":"T1"},
    {"id":"bad-dir","drive":"C1","sense":"C2","terminal":"T2"}
  ]
}`

const voltageFailureFixture = `{
  "provenance": "failure-voltage",
  "voltage": 3.3,
  "nodes": [
    {"id":"C1","kind":"drive"},{"id":"C2","kind":"sense"},
    {"id":"X","kind":"junction"},{"id":"Y","kind":"junction"},
    {"id":"T","kind":"terminal"}
  ],
  "edges": [
    {"id":"v1","from":"C1","to":"X","minV":3.0,"maxV":3.6},
    {"id":"v2","from":"X","to":"T","minV":4.0,"maxV":5.0},
    {"id":"v3","from":"C2","to":"Y","minV":3.0,"maxV":3.6},
    {"id":"v4","from":"Y","to":"T","minV":3.0,"maxV":3.6}
  ],
  "exclusiveGroups": [],
  "phases": [{"id":"pV","drive":"C1","sense":"C2","terminal":"T"}]
}`

const mutexFailureFixture = `{
  "provenance": "failure-mutex",
  "voltage": 3.3,
  "nodes": [
    {"id":"C1","kind":"drive"},{"id":"C2","kind":"sense"},
    {"id":"X","kind":"junction"},{"id":"Y","kind":"junction"},
    {"id":"T","kind":"terminal"}
  ],
  "edges": [
    {"id":"m1","from":"C1","to":"X","minV":3.0,"maxV":3.6},
    {"id":"d2","from":"X","to":"T","minV":3.0,"maxV":3.6},
    {"id":"m2","from":"C2","to":"Y","minV":3.0,"maxV":3.6},
    {"id":"s2","from":"Y","to":"T","minV":3.0,"maxV":3.6}
  ],
  "exclusiveGroups":[["m1","m2"]],
  "phases": [{"id":"pM","drive":"C1","sense":"C2","terminal":"T"}]
}`

const separationFailureFixture = `{
  "provenance": "failure-separation",
  "voltage": 3.3,
  "nodes": [
    {"id":"C1","kind":"drive"},{"id":"C2","kind":"sense"},
    {"id":"X","kind":"junction"},{"id":"T","kind":"terminal"}
  ],
  "edges": [
    {"id":"q1","from":"C1","to":"X","minV":3.0,"maxV":3.6},
    {"id":"q2","from":"C2","to":"X","minV":3.0,"maxV":3.6},
    {"id":"q3","from":"X","to":"T","minV":3.0,"maxV":3.6}
  ],
  "exclusiveGroups": [],
  "phases": [{"id":"pS","drive":"C1","sense":"C2","terminal":"T"}]
}`

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------

func tcLoadScenario(t *testing.T) []byte {
	t.Helper()
	candidates := []string{filepath.Join("..", "data", "scenario.json"), filepath.Join("data", "scenario.json")}
	for _, p := range candidates {
		if b, err := os.ReadFile(p); err == nil {
			return b
		}
	}
	t.Fatal("cannot locate data/scenario.json")
	return nil
}

func tcServe(t *testing.T, h http.Handler, method, target, body string) (int, map[string]any, []byte) {
	t.Helper()
	var r io.Reader
	if body != "" {
		r = strings.NewReader(body)
	}
	req := httptest.NewRequest(method, target, r)
	w := httptest.NewRecorder()
	h.ServeHTTP(w, req)
	raw := w.Body.Bytes()
	var m map[string]any
	_ = json.Unmarshal(raw, &m)
	return w.Code, m, raw
}

func tcStrSlice(m map[string]any, key string) []string {
	raw, ok := m[key].([]any)
	if !ok {
		return nil
	}
	out := make([]string, 0, len(raw))
	for _, v := range raw {
		if s, ok := v.(string); ok {
			out = append(out, s)
		}
	}
	return out
}

func tcPhaseMap(t *testing.T, out map[string]any, id string) map[string]any {
	t.Helper()
	phases, ok := out["phases"].([]any)
	if !ok {
		t.Fatalf("response has no phases array: %v", out)
	}
	for _, p := range phases {
		pm := p.(map[string]any)
		if pm["id"] == id {
			return pm
		}
	}
	t.Fatalf("phase %q not found in %v", id, out)
	return nil
}

func tcSolveJSON(t *testing.T, fixture string) map[string]any {
	t.Helper()
	h := NewHandler([]byte(fixture))
	code, out, raw := tcServe(t, h, "POST", "/api/plan", "{}")
	if code != http.StatusOK {
		t.Fatalf("plan status=%d body=%s", code, raw)
	}
	return out
}

// ---------------------------------------------------------------------------
// TestTaskNormal: public sample contract + joint tradeoff + tie-break +
// voltage override + low-level lex ordering.
// ---------------------------------------------------------------------------

func TestTaskNormal(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// ---- Public scenario exactly as pinned by CONTRACT.md -------------
		pub := tcLoadScenario(t)
		h := NewHandler(pub)
		code, out, raw := tcServe(t, h, "POST", "/api/plan", "{}")
		c.Check(code == 200, "public plan status 200, got %d body=%s", code, raw)
		c.Check(out["totalSwitchToggles"] == float64(8), "public totalSwitchToggles=8, got %v", out["totalSwitchToggles"])
		phases, ok := out["phases"].([]any)
		c.Check(ok && len(phases) == 2, "public plan has exactly 2 phases, got %v", out["phases"])
		if ok && len(phases) == 2 {
			p1 := phases[0].(map[string]any)
			c.Check(p1["id"] == "p1", "p1 id")
			c.Check(tcStrSlice(p1, "drive") != nil && strings.Join(tcStrSlice(p1, "drive"), ",") == "r1,r2", "p1 drive=[r1,r2], got %v", p1["drive"])
			c.Check(tcStrSlice(p1, "sense") != nil && strings.Join(tcStrSlice(p1, "sense"), ",") == "r3,r4", "p1 sense=[r3,r4], got %v", p1["sense"])
			c.Check(strings.Join(tcStrSlice(p1, "close"), ",") == "r1,r2,r3,r4", "p1 close=r1,r2,r3,r4, got %v", p1["close"])
			c.Check(len(tcStrSlice(p1, "open")) == 0, "p1 open empty, got %v", p1["open"])

			p2 := phases[1].(map[string]any)
			c.Check(p2["id"] == "p2", "p2 id")
			c.Check(strings.Join(tcStrSlice(p2, "drive"), ",") == "r1,r5", "p2 drive=[r1,r5], got %v", p2["drive"])
			c.Check(strings.Join(tcStrSlice(p2, "sense"), ",") == "r3,r6", "p2 sense=[r3,r6], got %v", p2["sense"])
			c.Check(strings.Join(tcStrSlice(p2, "close"), ",") == "r5,r6", "p2 close=[r5,r6] sorted, got %v", p2["close"])
			c.Check(strings.Join(tcStrSlice(p2, "open"), ",") == "r2,r4", "p2 open=[r2,r4] sorted, got %v", p2["open"])
			tog1 := len(tcStrSlice(p1, "open")) + len(tcStrSlice(p1, "close"))
			tog2 := len(tcStrSlice(p2, "open")) + len(tcStrSlice(p2, "close"))
			c.Check(tog1 == 4 && tog2 == 4 && tog1+tog2 == 8, "per-phase toggles 4+4=8, got %d+%d", tog1, tog2)
		}

		// ---- Required joint-planning tradeoff ---------------------------
		to := tcSolveJSON(t, tradeoffFixture)
		c.Check(to["totalSwitchToggles"] == float64(10), "tradeoff global optimum total=10, got %v", to["totalSwitchToggles"])
		t1 := tcPhaseMap(t, to, "p1")
		t2 := tcPhaseMap(t, to, "p2")
		c.Check(strings.Join(tcStrSlice(t1, "drive"), ",") == "c_d1,c_d2,c_d3",
			"tradeoff p1 must abandon 2-edge local shortest drive and take 3-edge corridor, got %v", t1["drive"])
		c.Check(strings.Join(tcStrSlice(t1, "sense"), ",") == "c_s1,c_s2,c_s3",
			"tradeoff p1 must abandon local shortest sense route, got %v", t1["sense"])
		c.Check(len(tcStrSlice(t1, "drive")) == 3 && len(tcStrSlice(t1, "sense")) == 3, "chosen p1 routes are the longer ones (3 edges each)")
		c.Check(strings.Join(tcStrSlice(t1, "close"), ",") == "c_d1,c_d2,c_d3,c_s1,c_s2,c_s3", "tradeoff p1 close all six, got %v", t1["close"])
		c.Check(len(tcStrSlice(t1, "open")) == 0, "tradeoff p1 open empty")
		c.Check(strings.Join(tcStrSlice(t2, "drive"), ",") == "c_d1,c_d2,p_d3", "tradeoff p2 drive shares corridor, got %v", t2["drive"])
		c.Check(strings.Join(tcStrSlice(t2, "sense"), ",") == "c_s1,c_s2,p_s3", "tradeoff p2 sense shares corridor, got %v", t2["sense"])
		c.Check(strings.Join(tcStrSlice(t2, "open"), ",") == "c_d3,c_s3", "tradeoff p2 open the dropped p1 tails, got %v", t2["open"])
		c.Check(strings.Join(tcStrSlice(t2, "close"), ",") == "p_d3,p_s3", "tradeoff p2 close terminal legs, got %v", t2["close"])
		// The greedy local-shortest p1 pair would force 14 toggles; the joint
		// optimum at 10 proves the planner does not optimize phase locally.
		c.Check(to["totalSwitchToggles"].(float64) < 14, "joint plan beats greedy-local cost 14 (got %v)", to["totalSwitchToggles"])

		// ---- Lexicographic tie-break for a single phase -----------------
		lo := tcSolveJSON(t, lexFixture)
		c.Check(lo["totalSwitchToggles"] == float64(4), "lex fixture min toggles=4, got %v", lo["totalSwitchToggles"])
		lp := tcPhaseMap(t, lo, "p")
		c.Check(strings.Join(tcStrSlice(lp, "drive"), ",") == "a1,a2", "lex tie-break picks smallest drive sequence [a1,a2], got %v", lp["drive"])
		c.Check(strings.Join(tcStrSlice(lp, "sense"), ",") == "b1,b2", "lex tie-break picks smallest sense sequence [b1,b2], got %v", lp["sense"])
		c.Check(lessStrings([]string{"r10"}, []string{"r2"}), "ID sequence lex order is byte-wise dictionary order (r10 < r2)")
		c.Check(!lessStrings([]string{"r2"}, []string{"r10"}), "lex order is a strict total order")

		// ---- Phase-level voltage override of root voltage ---------------
		// pHi (voltage 5.0) can only use the [4.5,5.5] parallel band; pLo
		// (root 3.3) only the [3.0,3.6] band. The two closed sets are
		// disjoint, so toggles = 4 (pHi from all-open) + 8 (swap all) = 12.
		vo := tcSolveJSON(t, voltageOverrideFixture)
		c.Check(vo["totalSwitchToggles"] == float64(12), "voltage-override fixture plans both phases (12 toggles), got %v", vo["totalSwitchToggles"])
		vh := tcPhaseMap(t, vo, "pHi")
		vl := tcPhaseMap(t, vo, "pLo")
		c.Check(strings.Join(tcStrSlice(vh, "drive"), ",") == "h1,h2", "phase voltage 5.0 accepts [4.5,5.5] drive, got %v", vh["drive"])
		c.Check(strings.Join(tcStrSlice(vh, "sense"), ",") == "h3,h4", "phase voltage 5.0 accepts [4.5,5.5] sense, got %v", vh["sense"])
		c.Check(strings.Join(tcStrSlice(vh, "close"), ",") == "h1,h2,h3,h4", "pHi closes its high-band set, got %v", vh["close"])
		c.Check(strings.Join(tcStrSlice(vl, "drive"), ",") == "l1,l2", "root voltage 3.3 used when phase omits voltage, got %v", vl["drive"])
		c.Check(strings.Join(tcStrSlice(vl, "sense"), ",") == "l3,l4", "pLo uses root-voltage low-band sense, got %v", vl["sense"])
		c.Check(strings.Join(tcStrSlice(vl, "open"), ",") == "h1,h2,h3,h4", "pLo opens the high-band set, got %v", vl["open"])
		c.Check(strings.Join(tcStrSlice(vl, "close"), ",") == "l1,l2,l3,l4", "pLo closes its low-band set, got %v", vl["close"])
	})
}

// ---------------------------------------------------------------------------
// TestTaskInteraction: real HTTP routing through NewHandler (in-process),
// page serving, /input read-only entry, PUT edit -> whole-sequence recompute,
// 400-on-invalid-replacement with state unchanged, and bad initial JSON 400.
// ---------------------------------------------------------------------------

func TestTaskInteraction(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		pub := tcLoadScenario(t)
		h := NewHandler(pub)

		// Interactive page is served from the embedded native-JS shell.
		code, _, htmlRaw := tcServe(t, h, "GET", "/", "")
		c.Check(code == 200, "GET / status 200, got %d", code)
		page := string(htmlRaw)
		c.Check(strings.Contains(page, "电测夹具针路规划"), "page has Chinese title")
		c.Check(strings.Contains(page, "/api/plan") && strings.Contains(page, "/api/graph"), "page references API endpoints")
		c.Check(strings.Contains(page, "phaseTabs") && strings.Contains(page, "edgeForm"), "page has phase tabs and edge editor hooks")
		c.Check(strings.Contains(page, "不发送任何硬件控制命令"), "page states no-hardware demo scope")
		c.Check(strings.Contains(page, "addEventListener") || strings.Contains(page, "fetch("), "page uses native JS")

		// Read-only raw input entry round-trips the initial bytes.
		code, _, inputRaw := tcServe(t, h, "GET", "/input", "")
		c.Check(code == 200, "GET /input status 200, got %d", code)
		var inputAny map[string]any
		c.Check(json.Unmarshal(inputRaw, &inputAny) == nil && inputAny["provenance"] == "人工构造的公开合成输入",
			"/input serves the original provenance fixture")
		c.Check(string(inputRaw) == string(pub), "/input is the immutable initialization bytes")

		// GET /api/graph reads the current graph.
		code, graph, _ := tcServe(t, h, "GET", "/api/graph", "")
		c.Check(code == 200 && graph["provenance"] == "人工构造的公开合成输入", "GET /api/graph returns current fixture")

		// Edit one edge (r2 voltage band excludes 3.3) via PUT; the whole
		// sequence must be recomputed and the plan must now fail at p1 with a
		// voltage witness naming r2.
		var edited map[string]any
		c.Check(json.Unmarshal(pub, &edited) == nil, "parse public fixture for edit")
		edges := edited["edges"].([]any)
		r2 := edges[1].(map[string]any)
		c.Check(r2["id"] == "r2", "second edge is r2 in public fixture")
		r2["minV"] = 4.0
		r2["maxV"] = 5.0
		editedBytes, _ := json.Marshal(edited)
		code, putOut, putRaw := tcServe(t, h, "PUT", "/api/graph", string(editedBytes))
		c.Check(code == 200, "PUT valid edited graph status 200, got %d body=%s", code, putRaw)
		c.Check(putOut["edges"] != nil, "PUT returns replaced graph")

		code, failOut, planRaw := tcServe(t, h, "POST", "/api/plan", "{}")
		c.Check(code == 200, "plan after edge edit still HTTP 200 (unsat is a body), got %d", code)
		c.Check(failOut["unsatisfiable"] == true, "edited r2 band makes plan unsatisfiable: %s", planRaw)
		c.Check(failOut["phase"] == "p1", "earliest failing phase is p1, got %v", failOut["phase"])
		wit, _ := failOut["witness"].(map[string]any)
		c.Check(wit != nil && wit["constraint"] == "电压", "witness constraint=电压, got %v", wit)
		c.Check(strings.Contains(strings.Join(tcStrSlice(wit, "edges"), ","), "r2"), "voltage witness names edited edge r2, got %v", wit["edges"])
		_, hasPhases := failOut["phases"]
		c.Check(!hasPhases, "unsatisfiable response carries no partial phases")

		// Invalid replacements must be 400 and leave the edited graph intact.
		code, badErr, badRaw := tcServe(t, h, "PUT", "/api/graph", "{not-json")
		c.Check(code == 400, "syntactically invalid PUT -> 400, got %d", code)
		c.Check(badErr["error"] != nil, "400 body is explicit JSON error: %s", badRaw)

		ghost := `{"nodes":[{"id":"a","kind":"junction"}],"edges":[{"id":"e1","from":"ghost","to":"a","minV":1,"maxV":2}],"phases":[{"id":"p","drive":"a","sense":"a","terminal":"a"}]}`
		code, semErr, semRaw := tcServe(t, h, "PUT", "/api/graph", ghost)
		c.Check(code == 400, "semantically invalid PUT (dangling ref) -> 400, got %d", code)
		c.Check(semErr["error"] != nil, "semantic 400 has error JSON: %s", semRaw)

		code, afterBad, _ := tcServe(t, h, "GET", "/api/graph", "")
		c.Check(code == 200, "GET graph after rejected PUT still 200")
		afterEdges := afterBad["edges"].([]any)
		r2After := afterEdges[1].(map[string]any)
		c.Check(r2After["minV"] == float64(4) && r2After["maxV"] == float64(5),
			"rejected PUT did not change current graph (r2 still [4,5]), got min=%v max=%v", r2After["minV"], r2After["maxV"])
		code, failAgain, _ := tcServe(t, h, "POST", "/api/plan", "{}")
		c.Check(code == 200 && failAgain["unsatisfiable"] == true, "plan still fails after rejected edits")

		// Restore the original public fixture via PUT; full plan is back.
		code, _, restoreRaw := tcServe(t, h, "PUT", "/api/graph", string(pub))
		c.Check(code == 200, "restore PUT status 200, got %d body=%s", code, restoreRaw)
		code, restored, _ := tcServe(t, h, "POST", "/api/plan", "{}")
		c.Check(code == 200 && restored["totalSwitchToggles"] == float64(8), "restored public plan total=8, got %v", restored["totalSwitchToggles"])
		rp1 := tcPhaseMap(t, restored, "p1")
		c.Check(strings.Join(tcStrSlice(rp1, "drive"), ",") == "r1,r2", "restored p1 drive r1,r2")

		// A handler built from broken initial JSON must expose 400 JSON on the
		// API while still serving the static page shell.
		badH := NewHandler([]byte("{broken-json"))
		code, initErr, initRaw := tcServe(t, badH, "POST", "/api/plan", "{}")
		c.Check(code == 400 && initErr["error"] != nil, "broken initial JSON -> POST /api/plan 400 JSON, code=%d body=%s", code, initRaw)
		code, getErr, _ := tcServe(t, badH, "GET", "/api/graph", "")
		c.Check(code == 400 && getErr["error"] != nil, "broken initial JSON -> GET /api/graph 400 JSON, code=%d", code)
		code, _, pageRaw2 := tcServe(t, badH, "GET", "/", "")
		c.Check(code == 200 && strings.Contains(string(pageRaw2), "电测夹具针路规划"), "page shell still served for broken initial input")
		code, _, _ = tcServe(t, badH, "GET", "/input", "")
		c.Check(code == 400, "/input rejects syntactically invalid initial bytes with 400, got %d", code)
	})
}

// ---------------------------------------------------------------------------
// TestTaskFailure: every witness constraint kind + earliest-phase reporting
// + HTTP 200 envelope with no partial phases.
// ---------------------------------------------------------------------------

func TestTaskFailure(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// Direction: earliest infeasible phase is "bad-dir" after feasible "ok".
		d := tcSolveJSON(t, directionFailureFixture)
		c.Check(d["unsatisfiable"] == true, "direction case flagged unsatisfiable")
		c.Check(d["phase"] == "bad-dir", "earliest non-extendable phase is bad-dir (ok is feasible), got %v", d["phase"])
		dw, _ := d["witness"].(map[string]any)
		c.Check(dw != nil && dw["constraint"] == "方向", "direction witness constraint=方向, got %v", dw)
		dEdges := tcStrSlice(dw, "edges")
		c.Check(tcContains(dEdges, "rev1"), "direction witness names reversed edge rev1, got %v", dEdges)
		c.Check(len(tcStrSlice(dw, "nodes")) >= 2, "direction witness carries endpoint nodes, got %v", dw["nodes"])
		_, dHasPhases := d["phases"]
		c.Check(!dHasPhases, "direction failure returns no phases")

		// Voltage interval exclusion.
		v := tcSolveJSON(t, voltageFailureFixture)
		c.Check(v["phase"] == "pV", "voltage case phase pV, got %v", v["phase"])
		vw, _ := v["witness"].(map[string]any)
		c.Check(vw["constraint"] == "电压", "voltage witness constraint=电压, got %v", vw)
		c.Check(strings.Join(tcStrSlice(vw, "edges"), ",") == "v2", "voltage witness names exactly the out-of-band edge v2, got %v", vw["edges"])
		c.Check(tcContains(tcStrSlice(vw, "nodes"), "X") && tcContains(tcStrSlice(vw, "nodes"), "T"), "voltage witness nodes are v2 endpoints X,T, got %v", vw["nodes"])

		// Exclusive group: the only separable pair must close both m1 and m2.
		m := tcSolveJSON(t, mutexFailureFixture)
		c.Check(m["phase"] == "pM", "mutex case phase pM, got %v", m["phase"])
		mw, _ := m["witness"].(map[string]any)
		c.Check(mw["constraint"] == "互斥", "mutex witness constraint=互斥, got %v", mw)
		mEdges := tcStrSlice(mw, "edges")
		c.Check(tcContains(mEdges, "m1") && tcContains(mEdges, "m2"), "mutex witness names both grouped edges m1,m2, got %v", mEdges)

		// Dual-path separation: both routes forced through X and share q3.
		s := tcSolveJSON(t, separationFailureFixture)
		c.Check(s["phase"] == "pS", "separation case phase pS, got %v", s["phase"])
		sw, _ := s["witness"].(map[string]any)
		c.Check(sw["constraint"] == "双路分离", "separation witness constraint=双路分离, got %v", sw)
		c.Check(tcContains(tcStrSlice(sw, "nodes"), "X"), "separation witness names shared intermediate X, got %v", sw["nodes"])
		c.Check(tcContains(tcStrSlice(sw, "edges"), "q3"), "separation witness names shared edge q3, got %v", sw["edges"])

		// HTTP status is 200 for all unsatisfiable envelopes.
		for name, fx := range map[string]string{
			"dir": directionFailureFixture, "volt": voltageFailureFixture,
			"mutex": mutexFailureFixture, "sep": separationFailureFixture,
		} {
			h := NewHandler([]byte(fx))
			code, out, raw := tcServe(t, h, "POST", "/api/plan", "{}")
			c.Check(code == 200, "%s failure envelope HTTP 200, got %d body=%s", name, code, raw)
			c.Check(out["unsatisfiable"] == true, "%s envelope unsatisfiable=true", name)
			w, ok := out["witness"].(map[string]any)
			c.Check(ok && w["constraint"] != nil, "%s envelope has witness.constraint", name)
			c.Check(len(tcStrSlice(w, "nodes")) > 0 || len(tcStrSlice(w, "edges")) > 0, "%s witness has concrete nodes/edges", name)
		}

		// Validation limits are enforced as 400 on replacement and the
		// current graph remains the previous valid fixture.
		var nodes strings.Builder
		for i := 0; i < 13; i++ {
			if i > 0 {
				nodes.WriteString(",")
			}
			fmt.Fprintf(&nodes, `{"id":"n%d","kind":"junction"}`, i)
		}
		tooMany := `{"voltage":3.3,"nodes":[` + nodes.String() +
			`,{"id":"z","kind":"terminal"}],"edges":[],"phases":[{"id":"p","drive":"n0","sense":"n1","terminal":"z"}]}`
		h := NewHandler([]byte(lexFixture))
		code, lim, raw := tcServe(t, h, "PUT", "/api/graph", tooMany)
		c.Check(code == 400 && lim["error"] != nil, "over-limit fixture rejected 400 with error, code=%d body=%s", code, raw)
		code, cur, _ := tcServe(t, h, "GET", "/api/graph", "")
		c.Check(code == 200 && cur["provenance"] == "lex-tiebreak", "rejected over-limit PUT leaves previous graph intact, code=%d", code)
	})
}
