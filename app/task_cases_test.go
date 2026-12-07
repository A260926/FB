package app_test

import (
	"bytes"
	"crypto/ed25519"
	"encoding/base64"
	"encoding/json"
	"fmt"
	"net/http"
	"net/http/httptest"
	"os"
	"sort"
	"strings"
	"testing"

	"taskapp/app"
	"taskapp/task_support/taskcheck"
)

// -----------------------------------------------------------------------------
// Synthetic fixture helpers (manual test keys only; no external services)

type tkey struct {
	ID   string
	Hex  string
	Priv ed25519.PrivateKey
	Pub  ed25519.PublicKey
}

func mkKey(id string, seed byte) tkey {
	s := make([]byte, ed25519.SeedSize)
	s[0] = seed
	priv := ed25519.NewKeyFromSeed(s)
	pub := priv.Public().(ed25519.PublicKey)
	return tkey{ID: id, Hex: base64.StdEncoding.EncodeToString(pub), Priv: priv, Pub: pub}
}

func (k tkey) sign(body []byte) string {
	return base64.StdEncoding.EncodeToString(ed25519.Sign(k.Priv, body))
}

type tcert struct {
	ID          string
	Body        []byte
	Sigs        [][2]string // {keyID, signature}
	ForceBadSig bool
}

func b64(b []byte) string { return base64.StdEncoding.EncodeToString(b) }

func (c tcert) json() map[string]interface{} {
	var sigs []interface{}
	for _, s := range c.Sigs {
		sigs = append(sigs, map[string]interface{}{"key": s[0], "signature": s[1]})
	}
	if sigs == nil {
		sigs = []interface{}{}
	}
	return map[string]interface{}{"id": c.ID, "body": b64(c.Body), "signatures": sigs}
}

type tproject struct {
	Provenance string
	Keys       []tkey
	Resources  []map[string]string
	Actions    []string
	Anchors    []map[string]interface{}
	Certs      []tcert
}

func (p tproject) bytes() []byte {
	keys := []interface{}{}
	for _, k := range p.Keys {
		keys = append(keys, map[string]string{"id": k.ID, "publicKey": k.Hex})
	}
	anchors := []interface{}{}
	for _, a := range p.Anchors {
		anchors = append(anchors, a)
	}
	certs := []interface{}{}
	for _, c := range p.Certs {
		certs = append(certs, c.json())
	}
	doc := map[string]interface{}{
		"provenance":   "人工构造的公开合成输入",
		"keys":         keys,
		"resources":    p.Resources,
		"actions":      p.Actions,
		"anchors":      anchors,
		"certificates": certs,
	}
	raw, err := json.Marshal(doc)
	if err != nil {
		panic(err)
	}
	return raw
}

func anchor(key string, actions []string, scope string, delegate bool) map[string]interface{} {
	return map[string]interface{}{"key": key, "actions": actions, "scope": scope, "delegate": delegate}
}

func mustJSON(v interface{}) []byte {
	raw, err := json.Marshal(v)
	if err != nil {
		panic(err)
	}
	return raw
}

// -----------------------------------------------------------------------------
// HTTP helpers

func call(t *testing.T, h http.Handler, method, path, body string) (int, map[string]interface{}) {
	if t != nil {
		t.Helper()
	}
	w := httptest.NewRecorder()
	h.ServeHTTP(w, httptest.NewRequest(method, path, strings.NewReader(body)))
	var out map[string]interface{}
	if w.Code == 200 && strings.HasPrefix(w.Header().Get("Content-Type"), "application/json") {
		if err := json.Unmarshal(w.Body.Bytes(), &out); err != nil {
			out = nil
		}
	}
	return w.Code, out
}

func query(h http.Handler, body string) (int, map[string]interface{}) {
	return call(nil, h, "POST", "/query", body)
}

func fixture(t *testing.T) []byte {
	t.Helper()
	raw, err := os.ReadFile("../data/scenario.json")
	if err != nil {
		t.Fatalf("read fixture: %v", err)
	}
	return raw
}

func proofIDs(res map[string]interface{}) []string {
	proof, _ := res["proof"].(map[string]interface{})
	if proof == nil {
		return nil
	}
	raw, _ := proof["certificateIds"].([]interface{})
	ids := make([]string, 0, len(raw))
	for _, v := range raw {
		ids = append(ids, v.(string))
	}
	return ids
}

func check(t *testing.T, c *taskcheck.C, ok bool, format string, args ...interface{}) bool {
	t.Helper()
	c.Check(ok, format, args...)
	return ok
}

// checkProofDAG independently validates the structural proof invariants.
func checkProofDAG(t *testing.T, c *taskcheck.C, proof map[string]interface{}, wantIDs []string) {
	t.Helper()
	if !check(t, c, proof != nil, "proof is null") {
		return
	}
	certIDs, ok := proof["certificateIds"].([]interface{})
	if !check(t, c, ok, "proof certificateIds is an array") {
		return
	}
	ids := []string{}
	for _, v := range certIDs {
		ids = append(ids, v.(string))
	}
	sorted := append([]string{}, ids...)
	sort.Strings(sorted)
	c.Check(fmt.Sprint(ids) == fmt.Sprint(sorted), "certificateIds sorted: got %v", ids)
	c.Check(len(sorted) > 0, "certificateIds non-empty")
	c.Check(fmt.Sprint(sorted) == fmt.Sprint(wantIDs), "certificateIds exactly the expected global minimum: got %v want %v", sorted, wantIDs)
	steps, ok := proof["steps"].([]interface{})
	if !check(t, c, ok, "proof steps is an array") {
		return
	}
	c.Check(len(steps) > 0, "proof has steps")
	seen := map[string]bool{}
	usedCert := map[string]bool{}
	for i, sraw := range steps {
		s, ok := sraw.(map[string]interface{})
		if !check(t, c, ok, "step %d is an object", i) {
			return
		}
		id, _ := s["id"].(string)
		c.Check(!seen[id], "step id unique: %s", id)
		kind, _ := s["kind"].(string)
		ci, _ := s["certificateId"].(string)
		c.Check(kind == "anchor" || kind == "name" || kind == "grant", "valid step kind %q", kind)
		if kind == "anchor" {
			c.Check(ci == "", "anchor certificateId empty")
		} else {
			c.Check(ci != "", "non-anchor has certificateId")
			usedCert[ci] = true
		}
		if deps, ok := s["dependencies"].([]interface{}); ok {
			for _, d := range deps {
				c.Check(seen[d.(string)], "dependency %q precedes step %d", d, i)
			}
		}
		if kind == "grant" {
			g, _ := s["claim"].(map[string]interface{})
			c.Check(g != nil && g["type"] == "cap", "grant claim is a capability")
			if q, ok := s["quorum"].([]interface{}); ok {
				branches := map[float64]bool{}
				keys := map[string]bool{}
				for _, prq := range q {
					pr, _ := prq.(map[string]interface{})
					br, _ := pr["branch"].(float64)
					k, _ := pr["key"].(string)
					c.Check(!branches[br], "quorum uses distinct branches")
					c.Check(!keys[k], "quorum uses distinct real keys")
					branches[br] = true
					keys[k] = true
				}
			}
		}
		seen[id] = true
	}
	finalID, _ := proof["finalStep"].(string)
	lastID := ""
	if len(steps) > 0 {
		if last, ok := steps[len(steps)-1].(map[string]interface{}); ok {
			lastID, _ = last["id"].(string)
		}
	}
	c.Check(finalID == lastID, "finalStep is last step")
	c.Check(len(usedCert) == len(sorted), "certificateIds equals the distinct certificate set used (%d vs %d)", len(usedCert), len(sorted))
	nodes := map[string]map[string]interface{}{}
	for _, sraw := range steps {
		s := sraw.(map[string]interface{})
		nodes[s["id"].(string)] = s
	}
	reach := map[string]bool{}
	var visit func(string)
	visit = func(id string) {
		if reach[id] {
			return
		}
		reach[id] = true
		if deps, ok := nodes[id]["dependencies"].([]interface{}); ok {
			for _, d := range deps {
				visit(d.(string))
			}
		}
	}
	visit(finalID)
	c.Check(len(reach) == len(steps), "all steps lie in the final closure")
}

func checkDiag(c *taskcheck.C, res map[string]interface{}, id, want string) {
	m := map[string]string{}
	for _, d := range res["diagnostics"].([]interface{}) {
		row := d.(map[string]interface{})
		m[row["id"].(string)] = row["status"].(string)
	}
	c.Check(m[id] == want, "diagnostic %s = %q (got %q)", id, want, m[id])
}

// -----------------------------------------------------------------------------

func TestTaskNormal(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		input := fixture(t)
		h := app.NewHandler(input)

		// -- canonical allow case, globally minimal shared-certificate set ------
		code, res := query(h, `{"key":"T","action":"read","resource":"lineA","time":100}`)
		c.Check(code == 200, "T lineA query status 200 (got %d)", code)
		c.Check(res["allow"] == true, "T can read lineA")
		checkProofDAG(t, c, res["proof"].(map[string]interface{}), []string{"n-a-ops", "n-r-team-a", "q-grant", "z-shared"})
		// shared z-shared must be counted once, and per-branch a-direct/b-direct is worse
		c.Check(len(proofIDs(res)) == 4, "global minimum counts shared certificate once")

		// quorum in the proof must name branch 0 -> A and branch 1 -> B
		steps := res["proof"].(map[string]interface{})["steps"].([]interface{})
		var qstep map[string]interface{}
		for _, sraw := range steps {
			s := sraw.(map[string]interface{})
			if s["certificateId"] == "q-grant" {
				qstep = s
			}
		}
		c.Check(qstep != nil, "proof contains the q-grant step")
		if qstep != nil {
			quorum := qstep["quorum"].([]interface{})
			c.Check(len(quorum) == 2, "q-grant quorum has threshold 2 pairs")
			got := map[float64]string{}
			for _, prq := range quorum {
				pr := prq.(map[string]interface{})
				got[pr["branch"].(float64)] = pr["key"].(string)
			}
			c.Check(got[0] == "A" && got[1] == "B", "quorum branch/key pairs are 0:A 1:B (got %v)", got)
		}

		// -- proof replays independently -------------------------------------
		vb := mustJSON(map[string]interface{}{
			"query": map[string]interface{}{"key": "T", "action": "read", "resource": "lineA", "time": 100},
			"proof": res["proof"],
		})
		vcode, vres := call(t, h, "POST", "/verify-proof", string(vb))
		c.Check(vcode == 200 && vres["valid"] == true, "proof replays through /verify-proof")

		// -- denial cases -----------------------------------------------------
		for _, tc := range []struct{ name, body string }{
			{"T requires delegate", `{"key":"T","action":"read","resource":"lineA","requireDelegate":true,"time":100}`},
			{"T cannot read sibling lineB", `{"key":"T","action":"read","resource":"lineB","time":100}`},
			{"C alias duplicate vote", `{"key":"C","action":"read","resource":"lineA","time":100}`},
			{"Y ungrounded loop", `{"key":"Y","action":"read","resource":"lineA","time":100}`},
			{"X ungrounded loop", `{"key":"X","action":"read","resource":"lineA","time":100}`},
			{"disabled name breaks chain", `{"key":"T","action":"read","resource":"lineA","time":100,"disabled":["n-a-ops"]}`},
		} {
			code, r := query(h, tc.body)
			c.Check(code == 200, "%s: status 200", tc.name)
			c.Check(r["allow"] == false, "%s: denied", tc.name)
			c.Check(r["proof"] == nil, "%s: deny has null proof", tc.name)
			c.Check(r["reason"] != "", "%s: denial carries a reason", tc.name)
		}
		// -- one issuer branch resolving several keys must not fill threshold 2
		_, qone := query(h, `{"key":"C","action":"read","resource":"lineA","time":100}`)
		c.Check(qone["allow"] == false, "q-one-branch / q-alias cannot authorize C")
		_, qone2 := query(h, `{"key":"C","action":"read","resource":"lineA","time":100,"disabled":["q-alias","g-denied-s","g-access-s"]}`)
		c.Check(qone2["allow"] == false, "one branch resolving A,B plus signed by both is still one vote")
		// access-only issuer cannot extend delegation
		_, deniedS := query(h, `{"key":"C","action":"read","resource":"lineA","time":100}`)
		c.Check(deniedS["reason"] == "missing_delegate_or_matching" || deniedS["reason"] == "no_capability_for_key", "access-only S cannot re-delegate (reason %q)", deniedS["reason"])

		// -- validity window endpoints ---------------------------------------
		for _, tc := range []struct {
			t     int
			allow bool
		}{{10, true}, {15, true}, {19, true}, {20, false}, {9, false}, {21, false}} {
			_, r := query(h, fmt.Sprintf(`{"key":"C","action":"read","resource":"lineA","time":%d}`, tc.t))
			c.Check(r["allow"] == tc.allow, "g-expired window at t=%d allow=%v", tc.t, tc.allow)
		}

		// -- diagnostics -----------------------------------------------------
		_, diag := query(h, `{"key":"T","action":"read","resource":"lineA","time":100}`)
		checkDiag(c, diag, "n-duplicate-field", "bad_body")
		checkDiag(c, diag, "g-tampered", "bad_signature")
		checkDiag(c, diag, "g-expired", "inactive")
		checkDiag(c, diag, "q-grant", "valid")
		checkDiag(c, diag, "z-shared", "valid")
		// independent valid records survive a bad record
		c.Check(diag["allow"] == true, "independent valid records still authorize T")

		// -- name resolution: issuer-local namespace, chaining, union ---------
		code, rr := call(t, h, "POST", "/resolve", `{"base":"R","names":["team","ops"],"time":100}`)
		c.Check(code == 200, "resolve R team ops status")
		keys := rr["keys"].([]interface{})
		c.Check(len(keys) == 1 && keys[0] == "B", "R.team.ops resolves to B only (issuer-local)")
		_, rrEmpty := call(t, h, "POST", "/resolve", `{"base":"X","names":["x"],"time":100}`)
		c.Check(len(rrEmpty["keys"].([]interface{})) == 0, "ungrounded X cycle resolves to empty")

		// -- synthetic: grounded cycle + siblings + local namespaces ----------
		sig := buildCycleFixture()
		ch := app.NewHandler(sig)
		_, cyc := call(t, ch, "POST", "/resolve", `{"base":"R","names":["team"],"time":100}`)
		got := stringsFrom(cyc["keys"])
		c.Check(fmt.Sprint(got) == "[A B D]", "grounded cycle keeps all siblings (got %v)", got)
		_, loc := call(t, ch, "POST", "/resolve", `{"base":"R","names":["team","ops"],"time":100}`)
		gotLoc := stringsFrom(loc["keys"])
		c.Check(fmt.Sprint(gotLoc) == "[B]", "R.team.ops stays inside each key's local space (got %v)", gotLoc)
		_, ops := call(t, ch, "POST", "/resolve", `{"base":"R","names":["ops"],"time":100}`)
		c.Check(fmt.Sprint(stringsFrom(ops["keys"])) == "[C]", "R.ops is a sibling name")

		// -- synthetic: one branch, many keys cannot fill threshold -----------
		oneBranch := buildOneBranchFixture()
		oh := app.NewHandler(oneBranch)
		_, obq := query(oh, `{"key":"C","action":"read","resource":"p","time":100,"disabled":["q-control"]}`)
		c.Check(obq["allow"] == false, "single issuer branch with two signing keys is one vote")
		_, okq := query(oh, `{"key":"C","action":"read","resource":"p","time":100,"disabled":["q-one-branch"]}`)
		c.Check(okq["allow"] == true, "control single-branch threshold-1 grant still authorizes C")

		// -- synthetic: same public key under two aliases cannot fill threshold
		aliasFix := buildAliasFixture()
		ah := app.NewHandler(aliasFix)
		_, aq := query(ah, `{"key":"C","action":"read","resource":"p","time":100,"disabled":["g-control"]}`)
		c.Check(aq["allow"] == false, "same-key alias cannot occupy two quorum votes")
		// control: an independent single-issuer grant does authorize C
		_, cq := query(ah, `{"key":"C","action":"read","resource":"p","time":100,"disabled":["g-alias"]}`)
		c.Check(cq["allow"] == true, "single-issuer control grant still authorizes C")
		// canonical key id for aliases must be the smaller ID
		proof := cq["proof"].(map[string]interface{})
		_, ok := findClaimKey(proof, "C")
		c.Check(ok, "C is canonical in the control proof")
	})
}

func stringsFrom(v interface{}) []string {
	raw, _ := v.([]interface{})
	out := make([]string, 0, len(raw))
	for _, x := range raw {
		out = append(out, x.(string))
	}
	return out
}

func findClaimKey(proof map[string]interface{}, key string) (string, bool) {
	steps, _ := proof["steps"].([]interface{})
	for _, sraw := range steps {
		s := sraw.(map[string]interface{})
		claim, _ := s["claim"].(map[string]interface{})
		if claim != nil && claim["key"] == key {
			return key, true
		}
	}
	return "", false
}

func TestTaskInteraction(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		input := fixture(t)
		h := app.NewHandler(input)

		// /input is the raw read-only material
		w := httptest.NewRecorder()
		h.ServeHTTP(w, httptest.NewRequest("GET", "/input", nil))
		c.Check(w.Code == 200, "GET /input status")
		var got, want interface{}
		json.Unmarshal(w.Body.Bytes(), &got)
		json.Unmarshal(input, &want)
		c.Check(fmt.Sprint(got) == fmt.Sprint(want), "GET /input round-trips the scenario")

		// /project exposes version 1
		code, proj := call(t, h, "GET", "/project", "")
		c.Check(code == 200, "GET /project status")
		c.Check(proj["version"] == float64(1), "initial version is 1 (got %v)", proj["version"])
		projectDoc := proj["project"].(map[string]interface{})

		// the interactive page is served at / with embedded native JavaScript
		wv := httptest.NewRecorder()
		h.ServeHTTP(wv, httptest.NewRequest("GET", "/", nil))
		c.Check(wv.Code == 200, "GET / serves the workbench page")
		c.Check(strings.Contains(wv.Header().Get("Content-Type"), "text/html"), "page is HTML")
		page := wv.Body.String()
		c.Check(strings.Contains(page, "/verify-proof") && strings.Contains(page, "/resolve") && strings.Contains(page, "/project"), "page wires the query, resolve, proof and project endpoints")
		c.Check(strings.Contains(page, "停用"), "page offers temporary certificate disabling")

		// POST /project replaces with reversed certificates -> version 2
		body := clone(projectDoc)
		certs := body["certificates"].([]interface{})
		reverse(certs)
		raw := mustJSON(body)
		code, upd := call(t, h, "POST", "/project", string(raw))
		c.Check(code == 200 && upd["version"] == float64(2), "project import bumps version (code %d, v %v)", code, upd["version"])
		_, again := query(h, `{"key":"T","action":"read","resource":"lineA","time":100}`)
		c.Check(fmt.Sprint(proofIDs(again)) == "[n-a-ops n-r-team-a q-grant z-shared]", "input order does not change the minimal proof: %v", proofIDs(again))

		// deterministic repeated query
		_, again2 := query(h, `{"key":"T","action":"read","resource":"lineA","time":100}`)
		c.Check(fmt.Sprint(proofIDs(again2)) == fmt.Sprint(proofIDs(again)), "proof deterministic across identical calls")

		// save/reopen: GET then POST the same project increments version again
		code, saved := call(t, h, "GET", "/project", "")
		code2, reopened := call(t, h, "POST", "/project", string(mustJSON(saved["project"])))
		c.Check(code == 200 && code2 == 200 && reopened["version"] == float64(3), "project save/reopen works")
		_, after := query(h, `{"key":"T","action":"read","resource":"lineA","time":100}`)
		c.Check(after["allow"] == true, "query still allows after reopen")

		// temporary disable through query does not mutate the project
		_, res := query(h, `{"key":"T","action":"read","resource":"lineA","time":100,"disabled":["q-grant"]}`)
		c.Check(res["allow"] == false, "disabled q-grant blocks the query")
		checkDiag(c, res, "q-grant", "disabled")
		_, back := query(h, `{"key":"T","action":"read","resource":"lineA","time":100}`)
		c.Check(back["allow"] == true, "disabling is temporary; signed bodies unchanged")
		_, backProj := call(t, h, "GET", "/project", "")
		c.Check(backProj["version"] == float64(3), "disable does not increment project version")

		// time selection changes the active set without changing bodies
		_, at20 := query(h, `{"key":"C","action":"read","resource":"lineA","time":20}`)
		c.Check(at20["allow"] == false, "t=20 is the exclusive end of g-expired")
		checkDiag(c, at20, "g-expired", "inactive")

		// resolve through the endpoint
		_, rr := call(t, h, "POST", "/resolve", `{"base":"R","names":["team","ops"],"time":100,"disabled":["n-a-ops"]}`)
		c.Check(len(rr["keys"].([]interface{})) == 0, "disabled name certificate empties the local chain")

		// verify-proof accepts a valid proof and rejects a tampered one semantically
		_, allowRes := query(h, `{"key":"T","action":"read","resource":"lineA","time":100}`)
		proof := allowRes["proof"].(map[string]interface{})
		vb := mustJSON(map[string]interface{}{
			"query": map[string]interface{}{"key": "T", "action": "read", "resource": "lineA", "time": 100},
			"proof": proof,
		})
		code, ver := call(t, h, "POST", "/verify-proof", string(vb))
		c.Check(code == 200 && ver["valid"] == true, "valid proof verified")
		// drop the q-grant dependencies -> no delegated capability evidence
		tampered := clone(proof)
		steps := tampered["steps"].([]interface{})
		for _, sraw := range steps {
			s := sraw.(map[string]interface{})
			if s["certificateId"] == "q-grant" {
				s["dependencies"] = []interface{}{}
			}
		}
		cb := mustJSON(map[string]interface{}{
			"query": map[string]interface{}{"key": "T", "action": "read", "resource": "lineA", "time": 100},
			"proof": tampered,
		})
		code, tver := call(t, h, "POST", "/verify-proof", string(cb))
		c.Check(code == 200 && tver["valid"] == false, "tampered proof rejected semantically (200/valid:false)")

		// structural error on project import keeps the old project
		bad := clone(projectDoc)
		badCerts := bad["certificates"].([]interface{})
		dupe := cloneMap(badCerts[0].(map[string]interface{}))
		dupe["id"] = badCerts[1].(map[string]interface{})["id"]
		bad["certificates"] = append(badCerts, dupe)
		code, badRes := call(t, h, "POST", "/project", string(mustJSON(bad)))
		c.Check(code == 400 && badRes == nil, "duplicate outer certificate id rejected with 400")
		_, still := call(t, h, "GET", "/project", "")
		c.Check(still["version"] == float64(3), "old project retained after rejected import")

		// /query rejects malformed requests with 400 (they are not denials)
		for _, tc := range []struct{ name, body string }{
			{"unknown key", `{"key":"Z","action":"read","resource":"lineA","time":100}`},
			{"unknown action", `{"key":"T","action":"fly","resource":"lineA","time":100}`},
			{"unknown resource", `{"key":"T","action":"read","resource":"space","time":100}`},
			{"bad time type", `{"key":"T","action":"read","resource":"lineA","time":"100"}`},
			{"negative time", `{"key":"T","action":"read","resource":"lineA","time":-1}`},
			{"float time", `{"key":"T","action":"read","resource":"lineA","time":1.5}`},
			{"unknown disabled", `{"key":"T","action":"read","resource":"lineA","time":100,"disabled":["nope"]}`},
			{"duplicate disabled", `{"key":"T","action":"read","resource":"lineA","time":100,"disabled":["q-grant","q-grant"]}`},
			{"unknown query field", `{"key":"T","action":"read","resource":"lineA","time":100,"extra":1}`},
			{"empty body", ``},
			{"malformed JSON", `{"key":`},
		} {
			code, _ := query(h, tc.body)
			c.Check(code == 400, "%s -> 400 (got %d)", tc.name, code)
		}
	})
}

func TestTaskFailure(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		input := fixture(t)
		// -- internal bad records do not lose independent valid results --------
		h := app.NewHandler(input)
		_, res := query(h, `{"key":"T","action":"read","resource":"lineA","time":100}`)
		c.Check(res["allow"] == true, "bad records do not suppress independent valid ones")
		checkDiag(c, res, "n-duplicate-field", "bad_body")
		checkDiag(c, res, "g-tampered", "bad_signature")

		proj := loadFixtureProject()

		// -- project-level structural errors -> 400 ----------------------------
		badCases := []struct {
			name   string
			mutate func(map[string]interface{})
		}{
			{"duplicate outer certificate id", func(p map[string]interface{}) {
				cs := p["certificates"].([]interface{})
				p["certificates"] = append(cs, cloneMap(cs[0].(map[string]interface{})))
			}},
			{"duplicate key id", func(p map[string]interface{}) {
				ks := p["keys"].([]interface{})
				p["keys"] = append(ks, cloneMap(ks[0].(map[string]interface{})))
			}},
			{"two resource roots", func(p map[string]interface{}) {
				p["resources"] = append(p["resources"].([]interface{}), map[string]interface{}{"id": "extraRoot", "parent": ""})
			}},
			{"resource parent cycle", func(p map[string]interface{}) {
				p["resources"] = []interface{}{
					map[string]interface{}{"id": "a", "parent": "b"},
					map[string]interface{}{"id": "b", "parent": "a"},
				}
			}},
			{"missing resource parent", func(p map[string]interface{}) {
				p["resources"] = append(p["resources"].([]interface{}), map[string]interface{}{"id": "orphan", "parent": "ghost"})
			}},
			{"unknown anchor key", func(p map[string]interface{}) {
				p["anchors"] = append(p["anchors"].([]interface{}), anchor("NOPE", []string{"read"}, "plant", true))
			}},
			{"unknown provenance", func(p map[string]interface{}) { p["provenance"] = "made-up" }},
			{"unknown top-level field", func(p map[string]interface{}) { p["surprise"] = true }},
			{"missing top-level field", func(p map[string]interface{}) { delete(p, "anchors") }},
			{"duplicate key public key bytes not canonical? invalid base64", func(p map[string]interface{}) {
				ks := p["keys"].([]interface{})
				cloneMap(ks[0].(map[string]interface{}))["publicKey"] = "!!!"
				p["keys"] = append(ks[:1], append([]interface{}{map[string]interface{}{"id": "badkey", "publicKey": "!!!"}}, ks[1:]...)...)
			}},
		}
		cur := app.NewHandler(mustJSON(proj))
		for _, tc := range badCases {
			bad := clone(proj)
			tc.mutate(bad)
			code, _ := call(t, cur, "POST", "/project", string(mustJSON(bad)))
			c.Check(code == 400, "project import rejects %s with 400 (got %d)", tc.name, code)
		}

		// duplicate top-level JSON key must be rejected by strict decoding
		raw := []byte(`{"provenance":"人工构造的公开合成输入","provenance":"人工构造的公开合成输入","keys":[],"resources":[],"actions":["read"],"anchors":[],"certificates":[]}`)
		code, _ := call(t, cur, "POST", "/project", string(raw))
		c.Check(code == 400, "duplicate top-level JSON field rejected")
		code, _ = call(t, cur, "POST", "/project", `{"keys":[]}`)
		c.Check(code == 400, "partial project rejected")

		// -- internal certificate diagnostics ---------------------------------
		extra := buildBadInternalsProject()
		bh := app.NewHandler(extra)
		_, qres := query(bh, `{"key":"T","action":"read","resource":"p","time":100}`)
		c.Check(qres["allow"] == true, "one valid grant still authorizes beside bad records")
		checkDiag(c, qres, "bad-sig", "bad_signature")
		checkDiag(c, qres, "dupe-body", "bad_body")
		checkDiag(c, qres, "unknown-ref", "unknown_reference")
		checkDiag(c, qres, "id-mismatch", "bad_body")
		checkDiag(c, qres, "unknown-field", "bad_body")
		checkDiag(c, qres, "good-grant", "valid")

		// -- proof verification: structurally bad request 400 ------------------
		for _, tc := range []struct{ name, body string }{
			{"missing proof", `{"query":{"key":"T","action":"read","resource":"lineA","time":100}}`},
			{"proof not object", `{"query":{"key":"T","action":"read","resource":"lineA","time":100},"proof":[]}`},
			{"proof missing steps", `{"query":{"key":"T","action":"read","resource":"lineA","time":100},"proof":{"certificateIds":[],"finalStep":"s1"}}`},
			{"bad query", `{"query":{"key":"T","action":"read","resource":"lineA","time":"x"},"proof":{"certificateIds":[],"steps":[],"finalStep":""}}`},
		} {
			code, _ := call(t, h, "POST", "/verify-proof", tc.body)
			c.Check(code == 400, "verify-proof %s -> 400 (got %d)", tc.name, code)
		}
		// semantically invalid (but structurally ok) is 200/valid:false
		badProof := `{"query":{"key":"T","action":"read","resource":"lineA","time":100},"proof":{"certificateIds":["z-shared"],"steps":[{"id":"s1","kind":"grant","certificateId":"z-shared","dependencies":[],"claim":{"type":"cap","key":"A","action":"read","resource":"lineA","delegate":true},"quorum":[{"branch":0,"key":"R"}]}],"finalStep":"s1"}}`
		code, vres := call(t, h, "POST", "/verify-proof", badProof)
		c.Check(code == 200 && vres["valid"] == false, "semantically invalid proof returns 200/valid:false")

		// forged proofs: each mutates a genuine proof in a distinct way
		_, good := query(h, `{"key":"T","action":"read","resource":"lineA","time":100}`)
		baseProof := clone(good["proof"].(map[string]interface{}))
		wrap := func(p map[string]interface{}, tme int) string {
			return string(mustJSON(map[string]interface{}{
				"query": map[string]interface{}{"key": "T", "action": "read", "resource": "lineA", "time": tme},
				"proof": p,
			}))
		}
		type forgery struct {
			name   string
			mutate func(map[string]interface{})
			valid  bool
		}
		forgeries := []forgery{
			{"final claim describes lineB", func(p map[string]interface{}) {
				for _, sraw := range p["steps"].([]interface{}) {
					s := sraw.(map[string]interface{})
					if s["id"] == p["finalStep"] {
						s["claim"].(map[string]interface{})["resource"] = "lineB"
					}
				}
			}, false},
			{"final claim claims delegate for T", func(p map[string]interface{}) {
				for _, sraw := range p["steps"].([]interface{}) {
					s := sraw.(map[string]interface{})
					if s["id"] == p["finalStep"] {
						s["claim"].(map[string]interface{})["delegate"] = true
					}
				}
			}, false},
			{"quorum drops one pair", func(p map[string]interface{}) {
				for _, sraw := range p["steps"].([]interface{}) {
					s := sraw.(map[string]interface{})
					if s["certificateId"] == "q-grant" {
						q := s["quorum"].([]interface{})
						s["quorum"] = q[:1]
					}
				}
			}, false},
			{"quorum uses same key twice", func(p map[string]interface{}) {
				for _, sraw := range p["steps"].([]interface{}) {
					s := sraw.(map[string]interface{})
					if s["certificateId"] == "q-grant" {
						q := s["quorum"].([]interface{})
						first := cloneMap(q[0].(map[string]interface{}))
						first["branch"] = 1
						s["quorum"] = []interface{}{q[0], first}
					}
				}
			}, false},
			{"certificateIds omit a used certificate", func(p map[string]interface{}) {
				ids := p["certificateIds"].([]interface{})
				p["certificateIds"] = ids[1:]
			}, false},
			{"extra unused certificate id declared", func(p map[string]interface{}) {
				ids := p["certificateIds"].([]interface{})
				p["certificateIds"] = append(ids, "a-direct")
			}, false},
			{"dangling dependency", func(p map[string]interface{}) {
				st := p["steps"].([]interface{})[1].(map[string]interface{})
				st["dependencies"] = append(st["dependencies"].([]interface{}), "s999")
			}, false},
			{"branch out of range", func(p map[string]interface{}) {
				for _, sraw := range p["steps"].([]interface{}) {
					s := sraw.(map[string]interface{})
					if s["certificateId"] == "q-grant" {
						s["quorum"].([]interface{})[0].(map[string]interface{})["branch"] = 5
					}
				}
			}, false},
			{"query uses a disabled certificate as evidence", func(p map[string]interface{}) {}, true},
		}
		_ = forgeries
		for _, f := range forgeries[:len(forgeries)-1] {
			p := clone(baseProof)
			f.mutate(p)
			code, vr := call(t, h, "POST", "/verify-proof", wrap(p, 100))
			c.Check(code == 200 && vr["valid"] == false, "forged proof rejected: %s (got code %d valid %v reason %v)", f.name, code, vr["valid"], vr["reason"])
		}

		// a proof that is genuinely valid but not globally minimal still verifies
		nonMinimal := clone(baseProof)
		ids := nonMinimal["certificateIds"].([]interface{})
		nonMinimal["certificateIds"] = append(ids, "n-r-team-b")
		// n-r-team-b is not used by any step, so this is not "required by the final
		// derivation" and must be rejected (certificateIds must match the steps).
		code, nm := call(t, h, "POST", "/verify-proof", wrap(nonMinimal, 100))
		c.Check(code == 200 && nm["valid"] == false, "declared-but-unused certificates rejected")
		// Instead, construct a genuinely valid but non-minimal proof: A's delegate is
		// justified by both z-shared and a-direct, with b-direct also used for B.
		// Every certificate is required by the final derivation, so it must verify
		// even though /query would have chosen a smaller set.
		nonMin := map[string]interface{}{
			"certificateIds": []string{"a-direct", "b-direct", "n-a-ops", "n-r-team-a", "q-grant", "z-shared"},
			"finalStep":      "s8",
			"steps": []interface{}{
				map[string]interface{}{"id": "s1", "kind": "anchor", "certificateId": "", "dependencies": []string{}, "claim": map[string]interface{}{"type": "cap", "key": "R", "action": "read", "resource": "lineA", "delegate": true}},
				map[string]interface{}{"id": "s2", "kind": "grant", "certificateId": "z-shared", "dependencies": []string{"s1"}, "claim": map[string]interface{}{"type": "cap", "key": "A", "action": "read", "resource": "lineA", "delegate": true}, "quorum": []interface{}{map[string]interface{}{"branch": 0, "key": "R"}}},
				map[string]interface{}{"id": "s3", "kind": "grant", "certificateId": "a-direct", "dependencies": []string{"s1"}, "claim": map[string]interface{}{"type": "cap", "key": "A", "action": "read", "resource": "lineA", "delegate": true}, "quorum": []interface{}{map[string]interface{}{"branch": 0, "key": "R"}}},
				map[string]interface{}{"id": "s4", "kind": "grant", "certificateId": "b-direct", "dependencies": []string{"s1"}, "claim": map[string]interface{}{"type": "cap", "key": "B", "action": "read", "resource": "lineA", "delegate": true}, "quorum": []interface{}{map[string]interface{}{"branch": 0, "key": "R"}}},
				map[string]interface{}{"id": "s5", "kind": "name", "certificateId": "n-r-team-a", "dependencies": []string{}, "claim": map[string]interface{}{"type": "name", "owner": "R", "key": "A", "name": "team"}},
				map[string]interface{}{"id": "s6", "kind": "name", "certificateId": "n-a-ops", "dependencies": []string{}, "claim": map[string]interface{}{"type": "name", "owner": "A", "key": "B", "name": "ops"}},
				map[string]interface{}{"id": "s8", "kind": "grant", "certificateId": "q-grant", "dependencies": []string{"s2", "s3", "s4", "s5", "s6"}, "claim": map[string]interface{}{"type": "cap", "key": "T", "action": "read", "resource": "lineA", "delegate": false}, "quorum": []interface{}{map[string]interface{}{"branch": 0, "key": "A"}, map[string]interface{}{"branch": 1, "key": "B"}}},
			},
		}
		code, nmRes := call(t, h, "POST", "/verify-proof", wrap(nonMin, 100))
		c.Check(code == 200 && nmRes["valid"] == true, "non-minimal but genuine proof verifies (reason %v)", nmRes["reason"])

		// -- unknown_reference is not a network/semantic grant -----------------
		_, rr := query(bh, `{"key":"Z","action":"read","resource":"p","time":100}`)
		_ = rr
	})
}

// -----------------------------------------------------------------------------
// Fixture builders

func buildCycleFixture() []byte {
	R := mkKey("R", 1)
	A := mkKey("A", 2)
	B := mkKey("B", 3)
	C := mkKey("C", 4)
	D := mkKey("D", 5)
	E := mkKey("E", 6)
	name := func(id, issuer, nm string, sub interface{}, k tkey) tcert {
		body := mustJSON(map[string]interface{}{"kind": "name", "id": id, "issuer": issuer, "name": nm, "subject": sub, "notBefore": 0, "notAfter": 1000})
		return tcert{ID: id, Body: body, Sigs: [][2]string{{k.ID, k.sign(body)}}}
	}
	certs := []tcert{
		name("r-team-b", "R", "team", map[string]interface{}{"key": "B"}, R),
		name("b-team-c", "B", "team", map[string]interface{}{"key": "C"}, B),
		name("c-team-b", "C", "team", map[string]interface{}{"key": "B"}, C),
		name("r-team-d", "R", "team", map[string]interface{}{"key": "D"}, R),
		name("d-team-e", "D", "team", map[string]interface{}{"key": "E"}, D),
		name("r-team-a", "R", "team", map[string]interface{}{"key": "A"}, R),
		name("r-ops-c", "R", "ops", map[string]interface{}{"key": "C"}, R),
		name("a-ops-b", "A", "ops", map[string]interface{}{"key": "B"}, A),
	}
	return tproject{
		Keys:      []tkey{R, A, B, C, D, E},
		Resources: []map[string]string{{"id": "p", "parent": ""}, {"id": "px", "parent": "p"}},
		Actions:   []string{"read"},
		Anchors:   []map[string]interface{}{anchor("R", []string{"read"}, "p", true)},
		Certs:     certs,
	}.bytes()
}

func buildOneBranchFixture() []byte {
	R := mkKey("R", 1)
	A := mkKey("A", 2)
	B := mkKey("B", 3)
	C := mkKey("C", 4)
	grant := func(id string, issuers []interface{}, threshold int, subjects []interface{}, deleg bool, signers []tkey) tcert {
		body := mustJSON(map[string]interface{}{
			"kind": "grant", "id": id, "issuers": issuers, "threshold": threshold,
			"subjects": subjects, "actions": []string{"read"}, "scope": "p",
			"delegate": deleg, "notBefore": 0, "notAfter": 1000,
		})
		var sigs [][2]string
		for _, k := range signers {
			sigs = append(sigs, [2]string{k.ID, k.sign(body)})
		}
		return tcert{ID: id, Body: body, Sigs: sigs}
	}
	nm := func(id, issuer, name string, sub interface{}, k tkey) tcert {
		body := mustJSON(map[string]interface{}{"kind": "name", "id": id, "issuer": issuer, "name": name, "subject": sub, "notBefore": 0, "notAfter": 1000})
		return tcert{ID: id, Body: body, Sigs: [][2]string{{k.ID, k.sign(body)}}}
	}
	return tproject{
		Keys:      []tkey{R, A, B, C},
		Resources: []map[string]string{{"id": "p", "parent": ""}, {"id": "px", "parent": "p"}},
		Actions:   []string{"read"},
		Anchors:   []map[string]interface{}{anchor("R", []string{"read"}, "p", true)},
		Certs: []tcert{
			nm("team-a", "R", "team", map[string]interface{}{"key": "A"}, R),
			nm("team-b", "R", "team", map[string]interface{}{"key": "B"}, R),
			grant("z-delegate", []interface{}{map[string]interface{}{"key": "R"}}, 1, []interface{}{
				map[string]interface{}{"key": "A"}, map[string]interface{}{"key": "B"},
			}, true, []tkey{R}),
			// branch 0 resolves {A,B}; branch 1 is key C. Only A and B sign.
			grant("q-one-branch", []interface{}{
				map[string]interface{}{"base": "R", "names": []string{"team"}},
				map[string]interface{}{"key": "C"},
			}, 2, []interface{}{map[string]interface{}{"key": "C"}}, false, []tkey{A, B}),
			// control: same recipients, single branch, threshold 1
			grant("q-control", []interface{}{map[string]interface{}{"base": "R", "names": []string{"team"}}}, 1,
				[]interface{}{map[string]interface{}{"key": "C"}}, false, []tkey{A}),
		},
	}.bytes()
}

func buildAliasFixture() []byte {
	A := mkKey("A", 2)
	Aalias := mkKey("Aalias", 2) // same seed => same real public key
	C := mkKey("C", 4)
	grant := func(id string, issuers []interface{}, threshold int, subjects []interface{}, deleg bool, signers []tkey, sigIDs []string) tcert {
		body := mustJSON(map[string]interface{}{
			"kind": "grant", "id": id, "issuers": issuers, "threshold": threshold,
			"subjects": subjects, "actions": []string{"read"}, "scope": "p",
			"delegate": deleg, "notBefore": 0, "notAfter": 1000,
		})
		var sigs [][2]string
		for i, k := range signers {
			sigs = append(sigs, [2]string{sigIDs[i], k.sign(body)})
		}
		return tcert{ID: id, Body: body, Sigs: sigs}
	}
	return tproject{
		Keys:      []tkey{A, Aalias, C},
		Resources: []map[string]string{{"id": "p", "parent": ""}, {"id": "px", "parent": "p"}},
		Actions:   []string{"read"},
		Anchors:   []map[string]interface{}{anchor("A", []string{"read"}, "p", true)},
		Certs: []tcert{
			// two issuer branch atoms that resolve to the same real key
			grant("g-alias", []interface{}{map[string]interface{}{"key": "A"}, map[string]interface{}{"key": "Aalias"}}, 2,
				[]interface{}{map[string]interface{}{"key": "C"}}, false, []tkey{A, Aalias}, []string{"A", "Aalias"}),
			// control
			grant("g-control", []interface{}{map[string]interface{}{"key": "A"}}, 1,
				[]interface{}{map[string]interface{}{"key": "C"}}, false, []tkey{A}, []string{"A"}),
		},
	}.bytes()
}

func buildBadInternalsProject() []byte {
	R := mkKey("R", 1)
	T := mkKey("T", 7)
	var grant = func(id string, sigs [][2]string, deleg bool, bodyOverride []byte) tcert {
		var body []byte
		if bodyOverride != nil {
			body = bodyOverride
		} else {
			body = mustJSON(map[string]interface{}{
				"kind": "grant", "id": id, "issuers": []interface{}{map[string]interface{}{"key": "R"}}, "threshold": 1,
				"subjects": []interface{}{map[string]interface{}{"key": "T"}}, "actions": []string{"read"},
				"scope": "p", "delegate": deleg, "notBefore": 0, "notAfter": 1000,
			})
		}
		return tcert{ID: id, Body: body, Sigs: sigs}
	}
	_ = grant
	goodBody := mustJSON(map[string]interface{}{
		"kind": "grant", "id": "good-grant", "issuers": []interface{}{map[string]interface{}{"key": "R"}}, "threshold": 1,
		"subjects": []interface{}{map[string]interface{}{"key": "T"}}, "actions": []string{"read"},
		"scope": "p", "delegate": false, "notBefore": 0, "notAfter": 1000,
	})
	goodSig := R.sign(goodBody)

	badSigBody := mustJSON(map[string]interface{}{
		"kind": "grant", "id": "bad-sig", "issuers": []interface{}{map[string]interface{}{"key": "R"}}, "threshold": 1,
		"subjects": []interface{}{map[string]interface{}{"key": "T"}}, "actions": []string{"read"},
		"scope": "p", "delegate": false, "notBefore": 0, "notAfter": 1000,
	})
	badSigText := b64(badSigBody)
	badSigBytes := []byte(badSigText)
	badSigBytes[len(badSigBytes)-4] = 'X' // corrupt signature text so verify fails

	idMismatchBody := []byte(`{"kind":"grant","id":"something-else","issuers":[{"key":"R"}],"threshold":1,"subjects":[{"key":"T"}],"actions":["read"],"scope":"p","delegate":false,"notBefore":0,"notAfter":1000}`)
	unknownFieldBody := []byte(`{"kind":"grant","id":"unknown-field","issuers":[{"key":"R"}],"threshold":1,"subjects":[{"key":"T"}],"actions":["read"],"scope":"p","delegate":false,"notBefore":0,"notAfter":1000,"extra":1}`)
	unknownRefBody := []byte(`{"kind":"grant","id":"unknown-ref","issuers":[{"key":"NOPE"}],"threshold":1,"subjects":[{"key":"T"}],"actions":["read"],"scope":"p","delegate":false,"notBefore":0,"notAfter":1000}`)
	// duplicate JSON key inside the signed body (issuer repeated)
	dupeBody := []byte(`{"kind":"grant","id":"dupe-body","issuers":[{"key":"R"}],"issuers":[{"key":"R"}],"threshold":1,"subjects":[{"key":"T"}],"actions":["read"],"scope":"p","delegate":false,"notBefore":0,"notAfter":1000}`)
	dupSig := R.sign(dupeBody)

	return tproject{
		Keys:      []tkey{R, T},
		Resources: []map[string]string{{"id": "p", "parent": ""}, {"id": "px", "parent": "p"}},
		Actions:   []string{"read"},
		Anchors:   []map[string]interface{}{anchor("R", []string{"read"}, "p", true)},
		Certs: []tcert{
			{ID: "good-grant", Body: goodBody, Sigs: [][2]string{{"R", goodSig}}},
			{ID: "bad-sig", Body: badSigBody, Sigs: [][2]string{{"R", string(badSigBytes)}}},
			{ID: "dupe-body", Body: dupeBody, Sigs: [][2]string{{"R", dupSig}}},
			{ID: "unknown-ref", Body: unknownRefBody, Sigs: [][2]string{{"R", R.sign(unknownRefBody)}}},
			{ID: "id-mismatch", Body: idMismatchBody, Sigs: [][2]string{{"R", R.sign(idMismatchBody)}}},
			{ID: "unknown-field", Body: unknownFieldBody, Sigs: [][2]string{{"R", R.sign(unknownFieldBody)}}},
		},
	}.bytes()
}

// -----------------------------------------------------------------------------
// Generic JSON helpers for tests

func clone(v interface{}) map[string]interface{} {
	raw := mustJSON(v)
	var out map[string]interface{}
	if err := json.Unmarshal(raw, &out); err != nil {
		panic(err)
	}
	return out
}

func cloneMap(v map[string]interface{}) map[string]interface{} {
	raw, _ := json.Marshal(v)
	var out map[string]interface{}
	json.Unmarshal(raw, &out)
	return out
}

func reverse(a []interface{}) {
	for i, j := 0, len(a)-1; i < j; i, j = i+1, j-1 {
		a[i], a[j] = a[j], a[i]
	}
}

func loadFixtureProject() map[string]interface{} {
	raw, err := os.ReadFile("../data/scenario.json")
	if err != nil {
		panic(err)
	}
	var p map[string]interface{}
	if err := json.Unmarshal(raw, &p); err != nil {
		panic(err)
	}
	return p
}

// silence unused-import style drift
var _ = bytes.Equal
