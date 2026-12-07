package app_test

import (
	"encoding/json"
	"fmt"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"

	"taskapp/app"
	"taskapp/task_support/taskcheck"
)

// publicScenario is the fixed human-constructed fixture from
// data/scenario.json, embedded so the regression group is self-contained
// regardless of the test working directory.
const publicScenario = `{
  "provenance": "人工构造的公开合成输入",
  "keys": "ab",
  "k": 3,
  "dictionary": [
    {"id": "a-shan", "code": "a", "text": "山", "cost": 1},
    {"id": "a-jiang", "code": "a", "text": "江", "cost": 1},
    {"id": "b-he", "code": "b", "text": "河", "cost": 1},
    {"id": "ab-shanhe", "code": "ab", "text": "山河", "cost": 3},
    {"id": "ab-jihe", "code": "ab", "text": "江河", "cost": 5},
    {"id": "ab-hai", "code": "ab", "text": "海", "cost": 4}
  ],
  "bigrams": [
    {"previous": "<s>", "next": "山", "cost": 0},
    {"previous": "<s>", "next": "江", "cost": 0},
    {"previous": "山", "next": "河", "cost": 0},
    {"previous": "江", "next": "河", "cost": 2}
  ],
  "defaultBigram": 0
}`

type httpResult struct {
	status int
	json   map[string]any
	text   string
}

func doRequest(t *testing.T, h http.Handler, method, target, body string) httpResult {
	t.Helper()
	reader := strings.NewReader(body)
	req := httptest.NewRequest(method, target, reader)
	if body != "" {
		req.Header.Set("Content-Type", "application/json")
	}
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	res := httpResult{status: rec.Code, text: rec.Body.String()}
	_ = json.Unmarshal(rec.Body.Bytes(), &res.json)
	return res
}

func jInt(v any) (int, bool) {
	f, ok := v.(float64)
	if !ok {
		return 0, false
	}
	return int(f), true
}

func candidateMaps(c *taskcheck.C, res httpResult) []map[string]any {
	raw, ok := res.json["candidates"].([]any)
	c.Check(ok, "response has candidates array (status=%d body=%s)", res.status, res.text)
	if !ok {
		return nil
	}
	out := make([]map[string]any, 0, len(raw))
	for _, item := range raw {
		m, ok := item.(map[string]any)
		c.Check(ok, "candidate is a JSON object, got %T", item)
		if ok {
			out = append(out, m)
		}
	}
	return out
}

func segmentMaps(c *taskcheck.C, cand map[string]any) []map[string]any {
	raw, ok := cand["segments"].([]any)
	c.Check(ok, "candidate %v has segments array", cand["text"])
	if !ok {
		return nil
	}
	out := make([]map[string]any, 0, len(raw))
	for _, item := range raw {
		if m, ok := item.(map[string]any); ok {
			out = append(out, m)
		} else {
			c.Check(false, "segment is object, got %T", item)
		}
	}
	return out
}

func checkInt(c *taskcheck.C, m map[string]any, key string, want int, ctx string) {
	got, ok := jInt(m[key])
	c.Check(ok && got == want, "%s: %s=%v want %d (body field)", ctx, key, m[key], want)
}

func checkStr(c *taskcheck.C, m map[string]any, key, want, ctx string) {
	got, _ := m[key].(string)
	c.Check(got == want, "%s: %s=%q want %q", ctx, key, got, want)
}

func mustMarshalScenario(c *taskcheck.C, scn app.Scenario) string {
	b, err := json.Marshal(scn)
	c.Check(err == nil, "marshal synthetic scenario: %v", err)
	return string(b)
}

// duplicateFloodScenario builds 101+ paths over the same tiny key string
// that collapse to five distinct outputs. It is the "many low-cost
// duplicate outputs must not crowd topK" regression.
func duplicateFloodScenario() app.Scenario {
	entries := make([]app.Entry, 0, 22)
	for i := 0; i < 10; i++ {
		entries = append(entries, app.Entry{ID: fmt.Sprintf("d%02d", i), Code: "a", Text: "重", Cost: 0})
	}
	for i := 0; i < 10; i++ {
		entries = append(entries, app.Entry{ID: fmt.Sprintf("e%02d", i), Code: "a", Text: "复", Cost: 0})
	}
	entries = append(entries,
		app.Entry{ID: "z-aa-chongchong", Code: "aa", Text: "重重", Cost: 0},
		app.Entry{ID: "q-aa-bie", Code: "aa", Text: "别", Cost: 1},
	)
	return app.Scenario{
		Provenance:    "duplicate-flood synthetic",
		Keys:          "aa",
		K:             20,
		Dictionary:    entries,
		Bigrams:       nil,
		DefaultBigram: 0,
	}
}

// boundaryCheapAbScenario makes the single "ab -> 山河" entry the cheapest
// representative of the same output that a|b produces, so confirming one
// word consumes TWO keys instead of one.
func boundaryCheapAbScenario() app.Scenario {
	return app.Scenario{
		Provenance: "boundary-switch synthetic",
		Keys:       "ab",
		K:          3,
		Dictionary: []app.Entry{
			{ID: "a-shan", Code: "a", Text: "山", Cost: 100},
			{ID: "b-he", Code: "b", Text: "河", Cost: 100},
			{ID: "ab-shanhe-cheap", Code: "ab", Text: "山河", Cost: 0},
		},
		Bigrams:       []app.Bigram{{Previous: "<s>", Next: "山河", Cost: 0}},
		DefaultBigram: 0,
	}
}

// complexityScenario explodes the search tree far past 300000 states.
func complexityScenario() app.Scenario {
	entries := make([]app.Entry, 0, 64)
	for i := 0; i < 64; i++ {
		entries = append(entries, app.Entry{ID: fmt.Sprintf("cx%02d", i), Code: "a", Text: "字", Cost: 0})
	}
	return app.Scenario{
		Provenance:    "complexity synthetic",
		Keys:          strings.Repeat("a", 8),
		K:             3,
		Dictionary:    entries,
		Bigrams:       nil,
		DefaultBigram: 0,
	}
}

// TestTaskNormal verifies decoding semantics: dedup-before-topK, cost and
// scalar ordering, representative ID tie break, boundary visibility,
// empty keys, context bigrams, and the served page/input entries.
func TestTaskNormal(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		h := app.NewHandler([]byte(publicScenario))

		// --- fixed public fixture: exact contract sample ---
		r := doRequest(t, h, "POST", "/api/decode", `{"keys":"ab","k":3}`)
		c.Check(r.status == http.StatusOK, "public decode status 200, got %d body=%s", r.status, r.text)
		cands := candidateMaps(c, r)
		c.Check(len(cands) == 3, "ab k3 yields exactly 3 deduped candidates, got %d", len(cands))
		if len(cands) == 3 {
			checkStr(c, cands[0], "text", "山河", "cand0")
			checkInt(c, cands[0], "cost", 2, "cand0")
			s0 := segmentMaps(c, cands[0])
			c.Check(len(s0) == 2, "山河 representative is a+b (2 segments), got %d", len(s0))
			if len(s0) == 2 {
				checkStr(c, s0[0], "id", "a-shan", "seg0")
				checkStr(c, s0[0], "code", "a", "seg0 code")
				checkStr(c, s0[0], "text", "山", "seg0 text")
				checkInt(c, s0[0], "start", 0, "seg0 start")
				checkInt(c, s0[0], "end", 1, "seg0 end")
				checkStr(c, s0[1], "id", "b-he", "seg1")
				checkInt(c, s0[1], "start", 1, "seg1 start")
				checkInt(c, s0[1], "end", 2, "seg1 end")
			}
			checkStr(c, cands[1], "text", "江河", "cand1")
			checkInt(c, cands[1], "cost", 4, "cand1")
			s1 := segmentMaps(c, cands[1])
			if len(s1) == 2 {
				checkStr(c, s1[0], "id", "a-jiang", "江河 seg0")
				checkStr(c, s1[1], "id", "b-he", "江河 seg1")
			}
			checkStr(c, cands[2], "text", "海", "cand2")
			checkInt(c, cands[2], "cost", 4, "cand2")
			s2 := segmentMaps(c, cands[2])
			c.Check(len(s2) == 1, "海 representative is ab (1 segment), got %d", len(s2))
			if len(s2) == 1 {
				checkStr(c, s2[0], "id", "ab-hai", "海 seg0")
				checkInt(c, s2[0], "start", 0, "海 start")
				checkInt(c, s2[0], "end", 2, "海 end")
			}
			// Cost-4 tie: Unicode scalar order puts 江 (U+6C5F) before 海 (U+6D77).
			c.Check(cands[1]["text"] == "江河" && cands[2]["text"] == "海",
				"cost tie ordered by Unicode scalar: 江河 before 海")
		}

		// k truncates AFTER dedup.
		rk1 := doRequest(t, h, "POST", "/api/decode", `{"keys":"ab","k":1}`)
		ck1 := candidateMaps(c, rk1)
		c.Check(len(ck1) == 1 && ck1[0]["text"] == "山河", "k=1 keeps only top deduped output, got %v", ck1)
		rk20 := doRequest(t, h, "POST", "/api/decode", `{"keys":"ab","k":20}`)
		c.Check(len(candidateMaps(c, rk20)) == 3, "k=20 still returns the 3 distinct outputs")

		// Decode is stateless: session stays at its initial revision.
		st := doRequest(t, h, "GET", "/api/state", "")
		c.Check(st.status == 200, "state readable after decodes")
		checkInt(c, st.json, "revision", 0, "session untouched by decode")
		checkStr(c, st.json, "keys", "ab", "session keys untouched")

		// Empty keys: exactly the empty-output / cost-0 / empty-segments candidate.
		re := doRequest(t, h, "POST", "/api/decode", `{"keys":"","k":3}`)
		ce := candidateMaps(c, re)
		c.Check(re.status == 200 && len(ce) == 1, "empty keys -> one candidate, status=%d", re.status)
		if len(ce) == 1 {
			checkStr(c, ce[0], "text", "", "empty output text")
			checkInt(c, ce[0], "cost", 0, "empty output cost")
			segs, ok := ce[0]["segments"].([]any)
			c.Check(ok && len(segs) == 0, "empty output segments is an empty array, got %v", ce[0]["segments"])
		}
		c.Check(strings.Contains(re.text, `"segments":[]`), "empty segments serialize as [] not null: %s", re.text)

		// Context bigrams are scored from the supplied previous word.
		rCtxJiang := doRequest(t, h, "POST", "/api/decode", `{"keys":"b","k":5,"context":"江"}`)
		cj := candidateMaps(c, rCtxJiang)
		if len(cj) == 1 {
			checkStr(c, cj[0], "text", "河", "context 江 candidate")
			checkInt(c, cj[0], "cost", 3, "江->河 bigram cost 2 + entry 1")
		} else {
			c.Check(false, "context 江 decode returned %d candidates", len(cj))
		}
		rCtxShan := doRequest(t, h, "POST", "/api/decode", `{"keys":"b","k":5,"context":"山"}`)
		cs := candidateMaps(c, rCtxShan)
		if len(cs) == 1 {
			checkInt(c, cs[0], "cost", 1, "山->河 explicit bigram cost 0 + entry 1")
		}
		rCtxDefault := doRequest(t, h, "POST", "/api/decode", `{"keys":"b","k":5}`)
		cd := candidateMaps(c, rCtxDefault)
		if len(cd) == 1 {
			checkInt(c, cd[0], "cost", 1, "default context <s> uses defaultBigram 0")
		}

		// --- many low-cost duplicate outputs: dedup must precede topK ---
		floodJSON := mustMarshalScenario(c, duplicateFloodScenario())
		hf := app.NewHandler([]byte(floodJSON))
		rf := doRequest(t, hf, "POST", "/api/decode", `{"keys":"aa","k":20}`)
		cf := candidateMaps(c, rf)
		c.Check(rf.status == 200, "flood decode 200, got %d %s", rf.status, rf.text)
		c.Check(len(cf) == 5, "101+ paths collapse to 5 distinct outputs, got %d: %s", len(cf), rf.text)
		byText := map[string]map[string]any{}
		for _, m := range cf {
			byText[m["text"].(string)] = m
		}
		mChong, okChong := byText["重重"]
		c.Check(okChong, "output 重重 exists")
		if okChong {
			m := mChong
			checkInt(c, m, "cost", 0, "重重 min cost")
			ss := segmentMaps(c, m)
			if len(ss) == 2 {
				checkStr(c, ss[0], "id", "d00", "重重 tie rep first id")
				checkStr(c, ss[1], "id", "d00", "重重 tie rep second id (d00,d00 beats z-aa-chongchong)")
			}
		}
		mFu, okFu := byText["复复"]
		c.Check(okFu, "output 复复 exists")
		if okFu {
			m := mFu
			ss := segmentMaps(c, m)
			if len(ss) == 2 {
				checkStr(c, ss[0], "id", "e00", "复复 tie rep")
				checkStr(c, ss[1], "id", "e00", "复复 tie rep second")
			}
		}
		mRepeat, okRepeat := byText["重复"]
		c.Check(okRepeat, "output 重复 exists")
		if okRepeat {
			m := mRepeat
			ss := segmentMaps(c, m)
			if len(ss) == 2 {
				checkStr(c, ss[0], "id", "d00", "重复 lex smallest first id d00")
				checkStr(c, ss[1], "id", "e00", "重复 lex smallest second id e00")
			}
		}
		// Full scalar+cost order with all costs equal: 复复 < 复重 < 重复 < 重重;
		// 别 costs 1 and sorts last despite scalar order.
		if len(cf) == 5 {
			checkStr(c, cf[0], "text", "复复", "flood order[0]")
			checkStr(c, cf[1], "text", "复重", "flood order[1]")
			checkStr(c, cf[2], "text", "重复", "flood order[2]")
			checkStr(c, cf[3], "text", "重重", "flood order[3]")
			checkStr(c, cf[4], "text", "别", "flood order[4] cost-first")
			checkInt(c, cf[4], "cost", 1, "别 cost")
		}
		// Precise topK=2 after dedup: enumeration-order flood of 重重 paths
		// must NOT crowd out the other cheap outputs.
		rf2 := doRequest(t, hf, "POST", "/api/decode", `{"keys":"aa","k":2}`)
		cf2 := candidateMaps(c, rf2)
		c.Check(len(cf2) == 2 && cf2[0]["text"] == "复复" && cf2[1]["text"] == "复重",
			"topK=2 after dedup returns 复复/复重, got %v", cf2)

		// --- same output, different word boundary: cheap ab path wins ---
		boundJSON := mustMarshalScenario(c, boundaryCheapAbScenario())
		hb := app.NewHandler([]byte(boundJSON))
		rb := doRequest(t, hb, "POST", "/api/decode", `{"keys":"ab","k":3}`)
		cb := candidateMaps(c, rb)
		c.Check(len(cb) == 1, "boundary fixture has one deduped 山河 output, got %d", len(cb))
		if len(cb) == 1 {
			checkStr(c, cb[0], "text", "山河", "boundary text")
			checkInt(c, cb[0], "cost", 0, "cheap ab path cost 0 beats a+b cost 200")
			ss := segmentMaps(c, cb[0])
			c.Check(len(ss) == 1, "representative is the single ab segment, got %d", len(ss))
			if len(ss) == 1 {
				checkStr(c, ss[0], "id", "ab-shanhe-cheap", "boundary rep id")
				checkStr(c, ss[0], "code", "ab", "boundary rep code consumes 2 keys")
				checkInt(c, ss[0], "start", 0, "boundary start")
				checkInt(c, ss[0], "end", 2, "boundary end")
			}
		}

		// --- page and raw input entry points ---
		page := doRequest(t, h, "GET", "/", "")
		c.Check(page.status == 200, "GET / serves page, got %d", page.status)
		c.Check(strings.Contains(page.text, "候选路径观察台") && strings.Contains(page.text, "/api/confirm"),
			"page is the native-JS observer with confirm wiring")
		page2 := doRequest(t, h, "GET", "/index.html", "")
		c.Check(page2.status == 200 && strings.Contains(page2.text, "key-caps"), "GET /index.html serves same page")
		input := doRequest(t, h, "GET", "/input", "")
		c.Check(input.status == 200 && strings.Contains(input.text, "人工构造的公开合成输入"),
			"GET /input preserves raw fixture, status=%d", input.status)
	})
}

// TestTaskInteraction drives the session state machine: revision-guarded
// key replacement, prefix confirmation with boundary-dependent key
// consumption, re-decoding on the remaining suffix with the new context,
// explicit undo with consumed-code reinsertion and edit preservation,
// and the confirm-then-edit-suffix-then-undo regression.
func TestTaskInteraction(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		h := app.NewHandler([]byte(publicScenario))

		// Initial session from fixture.
		st0 := doRequest(t, h, "GET", "/api/state", "")
		c.Check(st0.status == 200, "state 200")
		checkInt(c, st0.json, "revision", 0, "initial revision")
		checkStr(c, st0.json, "keys", "ab", "initial keys from fixture")
		checkInt(c, st0.json, "k", 3, "initial k from fixture")
		checkStr(c, st0.json, "committed", "", "initial committed")
		checkStr(c, st0.json, "context", "<s>", "initial context")

		// Confirm candidate #0 (山河, representative a-shan + b-he), first word.
		cf1 := doRequest(t, h, "POST", "/api/confirm", `{"revision":0,"candidateIndex":0,"wordCount":1}`)
		c.Check(cf1.status == 200, "confirm first word 200, got %d %s", cf1.status, cf1.text)
		checkInt(c, cf1.json, "revision", 1, "confirm increments revision")
		checkStr(c, cf1.json, "committed", "山", "committed is first word only")
		checkStr(c, cf1.json, "keys", "b", "a+b boundary: only code a consumed, one key removed")
		checkStr(c, cf1.json, "context", "山", "context becomes last committed word text")

		st1 := doRequest(t, h, "GET", "/api/state", "")
		checkStr(c, st1.json, "keys", "b", "state after confirm keys")
		checkStr(c, st1.json, "committed", "山", "state after confirm committed")

		// The remaining "b" is re-decoded under context 山 (not a path
		// crossing the confirm boundary).
		decB := doRequest(t, h, "POST", "/api/decode", `{"keys":"b","k":3,"context":"山"}`)
		cb := candidateMaps(c, decB)
		if len(cb) == 1 {
			checkStr(c, cb[0], "text", "河", "suffix re-decodes to 河")
			checkInt(c, cb[0], "cost", 1, "山->河 bigram is 0 in fixture")
		} else {
			c.Check(false, "suffix b under 山 expected one candidate, got %d", len(cb))
		}

		// Confirm the remaining word -> whole sentence committed, keys empty.
		cf2 := doRequest(t, h, "POST", "/api/confirm", `{"revision":1,"candidateIndex":0,"wordCount":1}`)
		c.Check(cf2.status == 200, "confirm second word 200: %s", cf2.text)
		checkInt(c, cf2.json, "revision", 2, "second confirm revision")
		checkStr(c, cf2.json, "committed", "山河", "both words committed")
		checkStr(c, cf2.json, "keys", "", "all keys consumed")
		checkStr(c, cf2.json, "context", "河", "context is 河")

		// Empty remaining keys decode to the special empty candidate.
		decEmpty := doRequest(t, h, "POST", "/api/decode", `{"keys":"","k":3,"context":"河"}`)
		ce := candidateMaps(c, decEmpty)
		c.Check(len(ce) == 1 && ce[0]["text"] == "", "empty suffix decodes to empty candidate")

		// Undo the most recent confirmation: restores pre-second-confirm
		// committed/context and prepends consumed "b" to current keys ("").
		uc1 := doRequest(t, h, "POST", "/api/unconfirm", `{"revision":2}`)
		c.Check(uc1.status == 200, "unconfirm #1 200: %s", uc1.text)
		checkInt(c, uc1.json, "revision", 3, "unconfirm revision")
		checkStr(c, uc1.json, "committed", "山", "undo restores committed 山")
		checkStr(c, uc1.json, "keys", "b", "undo reinserts consumed b")
		checkStr(c, uc1.json, "context", "山", "undo restores context 山")

		// Undo again -> initial state with both consumed codes back.
		uc2 := doRequest(t, h, "POST", "/api/unconfirm", `{"revision":3}`)
		c.Check(uc2.status == 200, "unconfirm #2 200: %s", uc2.text)
		checkInt(c, uc2.json, "revision", 4, "second unconfirm revision")
		checkStr(c, uc2.json, "committed", "", "undo all committed")
		checkStr(c, uc2.json, "keys", "ab", "both codes back in front")
		checkStr(c, uc2.json, "context", "<s>", "initial context restored")

		// No confirmation left -> 409.
		ucEmpty := doRequest(t, h, "POST", "/api/unconfirm", `{"revision":4}`)
		c.Check(ucEmpty.status == http.StatusConflict, "unconfirm with empty history -> 409, got %d", ucEmpty.status)
		checkStr(c, ucEmpty.json, "error", "no_confirmation", "empty-history error code")

		// Revision mismatches are rejected and never mutate the session.
		putBad := doRequest(t, h, "PUT", "/api/keys", `{"revision":99,"keys":"x"}`)
		c.Check(putBad.status == http.StatusConflict, "PUT stale revision -> 409, got %d", putBad.status)
		checkStr(c, putBad.json, "error", "revision_conflict", "PUT conflict code")
		cfStale := doRequest(t, h, "POST", "/api/confirm", `{"revision":0,"candidateIndex":0,"wordCount":1}`)
		c.Check(cfStale.status == http.StatusConflict, "confirm stale revision -> 409, got %d", cfStale.status)
		ucStale := doRequest(t, h, "POST", "/api/unconfirm", `{"revision":1}`)
		c.Check(ucStale.status == http.StatusConflict, "unconfirm stale revision -> 409, got %d", ucStale.status)
		stAfter := doRequest(t, h, "GET", "/api/state", "")
		checkInt(c, stAfter.json, "revision", 4, "failed mutations leave revision at 4")
		checkStr(c, stAfter.json, "keys", "ab", "failed PUT leaves keys ab")

		// A valid PUT replaces the pending string and bumps revision.
		putOK := doRequest(t, h, "PUT", "/api/keys", `{"revision":4,"keys":"b"}`)
		c.Check(putOK.status == 200, "PUT valid revision 200: %s", putOK.text)
		checkInt(c, putOK.json, "revision", 5, "PUT bumps revision to 5")
		checkStr(c, putOK.json, "keys", "b", "PUT replaces keys")

		// Confirm now re-derives candidates from the CURRENT session keys:
		// candidateIndex 0 is 河 for keys "b", not the old 山河.
		cfNew := doRequest(t, h, "POST", "/api/confirm", `{"revision":5,"candidateIndex":0,"wordCount":1}`)
		c.Check(cfNew.status == 200, "confirm against edited session 200: %s", cfNew.text)
		checkStr(c, cfNew.json, "committed", "河", "confirm uses current keys b -> 河")
		checkStr(c, cfNew.json, "keys", "", "b consumed")
		checkInt(c, cfNew.json, "revision", 6, "revision 6")

		// Invalid confirm parameters are rejected without mutation.
		cfIdx := doRequest(t, h, "POST", "/api/confirm", `{"revision":6,"candidateIndex":5,"wordCount":1}`)
		c.Check(cfIdx.status == http.StatusBadRequest, "candidateIndex out of range -> 400, got %d", cfIdx.status)
		cfWC := doRequest(t, h, "POST", "/api/confirm", `{"revision":6,"candidateIndex":0,"wordCount":2}`)
		c.Check(cfWC.status == http.StatusBadRequest, "wordCount beyond path length -> 400, got %d", cfWC.status)
		cfWC0 := doRequest(t, h, "POST", "/api/confirm", `{"revision":6,"candidateIndex":0,"wordCount":0}`)
		c.Check(cfWC0.status == http.StatusBadRequest, "wordCount 0 -> 400")
		cfBadJSON := doRequest(t, h, "POST", "/api/confirm", `{not json`)
		c.Check(cfBadJSON.status == http.StatusBadRequest, "malformed confirm body -> 400")
		stNoMut := doRequest(t, h, "GET", "/api/state", "")
		checkInt(c, stNoMut.json, "revision", 6, "rejected confirms do not bump revision")
		checkStr(c, stNoMut.json, "keys", "", "rejected confirms leave keys empty")

		// PUT input validation.
		for _, badKeys := range []string{"AB", "a1", strings.Repeat("a", 17), "山"} {
			body := fmt.Sprintf(`{"revision":6,"keys":%q}`, badKeys)
			r := doRequest(t, h, "PUT", "/api/keys", body)
			c.Check(r.status == http.StatusBadRequest, "PUT keys %q -> 400 got %d", badKeys, r.status)
		}
		stValid := doRequest(t, h, "GET", "/api/state", "")
		checkStr(c, stValid.json, "keys", "", "invalid PUTs never replace keys")

		// --- REQUIRED REGRESSION: confirm, edit suffix, then undo ---
		h2 := app.NewHandler([]byte(publicScenario))
		c2a := doRequest(t, h2, "POST", "/api/confirm", `{"revision":0,"candidateIndex":0,"wordCount":1}`)
		c.Check(c2a.status == 200 && c2a.json["keys"] == "b", "regression setup: confirm 山 leaves pending b")
		// Edit the remaining suffix after the confirmation: b -> ba.
		putEdit := doRequest(t, h2, "PUT", "/api/keys", `{"revision":1,"keys":"ba"}`)
		c.Check(putEdit.status == 200, "edit suffix after confirm 200: %s", putEdit.text)
		checkInt(c, putEdit.json, "revision", 2, "edit revision 2")
		checkStr(c, putEdit.json, "keys", "ba", "suffix edited to ba")
		// Undo must prepend the consumed "a" to the EDITED current string.
		u2 := doRequest(t, h2, "POST", "/api/unconfirm", `{"revision":2}`)
		c.Check(u2.status == 200, "undo after suffix edit 200: %s", u2.text)
		checkInt(c, u2.json, "revision", 3, "undo revision 3")
		checkStr(c, u2.json, "keys", "aba", "consumed a prepended to edited ba -> aba")
		checkStr(c, u2.json, "committed", "", "committed restored to empty")
		checkStr(c, u2.json, "context", "<s>", "context restored to <s>")
		// The restored string is fully decodable and covers all three keys.
		d3 := doRequest(t, h2, "POST", "/api/decode", `{"keys":"aba","k":5,"context":"<s>"}`)
		c3 := candidateMaps(c, d3)
		c.Check(d3.status == 200 && len(c3) > 0, "restored aba re-decodes with candidates, got %d (%s)", len(c3), d3.text)
		if len(c3) > 0 {
			ss := segmentMaps(c, c3[0])
			if len(ss) > 0 {
				last := ss[len(ss)-1]
				checkInt(c, last, "end", 3, "restored decode consumes all 3 keys")
			}
		}

		// --- Stack semantics across two confirms plus a suffix edit ---
		h3 := app.NewHandler([]byte(publicScenario))
		doRequest(t, h3, "POST", "/api/confirm", `{"revision":0,"candidateIndex":0,"wordCount":1}`) // consume a -> keys b
		doRequest(t, h3, "POST", "/api/confirm", `{"revision":1,"candidateIndex":0,"wordCount":1}`) // consume b -> keys ""
		put3 := doRequest(t, h3, "PUT", "/api/keys", `{"revision":2,"keys":"a"}`)
		c.Check(put3.status == 200, "edit empty suffix to a after two confirms")
		u3a := doRequest(t, h3, "POST", "/api/unconfirm", `{"revision":3}`)
		c.Check(u3a.status == 200, "undo latest (second) confirm 200: %s", u3a.text)
		checkStr(c, u3a.json, "keys", "ba", "second undo prepends consumed b to edited a -> ba")
		checkStr(c, u3a.json, "committed", "山", "after second undo committed is first confirm's 山")
		checkStr(c, u3a.json, "context", "山", "context back to 山")
		u3b := doRequest(t, h3, "POST", "/api/unconfirm", `{"revision":4}`)
		c.Check(u3b.status == 200, "undo first confirm 200: %s", u3b.text)
		checkStr(c, u3b.json, "keys", "aba", "first undo prepends consumed a to current ba -> aba")
		checkStr(c, u3b.json, "committed", "", "all committed cleared")
		checkStr(c, u3b.json, "context", "<s>", "context fully restored")

		// --- Boundary determines how many keys one confirmed word consumes ---
		boundJSON := mustMarshalScenario(c, boundaryCheapAbScenario())
		h4 := app.NewHandler([]byte(boundJSON))
		db := doRequest(t, h4, "POST", "/api/decode", `{"keys":"ab","k":3}`)
		cbBound := candidateMaps(c, db)
		c.Check(len(cbBound) == 1 && len(segmentMaps(c, cbBound[0])) == 1, "boundary fixture shows single ab representative")
		cf4 := doRequest(t, h4, "POST", "/api/confirm", `{"revision":0,"candidateIndex":0,"wordCount":1}`)
		c.Check(cf4.status == 200, "confirm single-segment 山河 200: %s", cf4.text)
		checkStr(c, cf4.json, "committed", "山河", "one confirmed WORD is the whole ab entry text")
		checkStr(c, cf4.json, "keys", "", "ab boundary: confirming one word consumes TWO keys")
		checkStr(c, cf4.json, "context", "山河", "context is the ab entry text 山河")
		// Contrast with the public fixture's #0 wordCount=1 result captured above.
		c.Check(cf1.json["keys"] == "b" && cf4.json["keys"] == "",
			"same output 山河: a+b rep consumes 1 key per first word, ab rep consumes 2")

		h5 := app.NewHandler([]byte(boundJSON))
		cf5 := doRequest(t, h5, "POST", "/api/confirm", `{"revision":0,"candidateIndex":0,"wordCount":2}`)
		c.Check(cf5.status == http.StatusBadRequest, "wordCount 2 on 1-segment path -> 400")
		st5 := doRequest(t, h5, "GET", "/api/state", "")
		checkInt(c, st5.json, "revision", 0, "rejected wordCount leaves revision 0")
		checkStr(c, st5.json, "keys", "ab", "rejected confirm leaves keys ab")
	})
}

// TestTaskFailure covers the explainable failure modes: complexity cap
// (422 too_complex, no truncated result, no session mutation), empty
// candidate lists (200 []), invalid dictionaries (400 with reasons while
// the page stays reachable), malformed/out-of-range requests (400), and
// routing/method handling.
func TestTaskFailure(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// --- complexity overflow -> exact 422 payload ---
		cxJSON := mustMarshalScenario(c, complexityScenario())
		hc := app.NewHandler([]byte(cxJSON))
		rcx := doRequest(t, hc, "POST", "/api/decode", `{"keys":"aaaaaaaa","k":3}`)
		c.Check(rcx.status == http.StatusUnprocessableEntity, "complex search -> 422, got %d body=%s", rcx.status, rcx.text)
		checkStr(c, rcx.json, "error", "too_complex", "422 error code exactly too_complex")
		c.Check(strings.TrimSpace(rcx.text) == `{"error":"too_complex"}`, "exact 422 body, got %s", rcx.text)
		// Confirm on a complex session input is rejected and changes nothing.
		ccx := doRequest(t, hc, "POST", "/api/confirm", `{"revision":0,"candidateIndex":0,"wordCount":1}`)
		c.Check(ccx.status == http.StatusUnprocessableEntity, "confirm over complex session -> 422, got %d", ccx.status)
		stcx := doRequest(t, hc, "GET", "/api/state", "")
		checkInt(c, stcx.json, "revision", 0, "complex confirm does not bump revision")
		checkStr(c, stcx.json, "keys", strings.Repeat("a", 8), "complex session keys unchanged")

		// --- a large-but-bounded search must still succeed (no false cap) ---
		big := app.Scenario{
			Provenance: "bounded-branch synthetic",
			Keys:       strings.Repeat("a", 16),
			K:          1,
			Dictionary: []app.Entry{
				{ID: "a-yi", Code: "a", Text: "乙", Cost: 0},
				{ID: "a-jia", Code: "a", Text: "甲", Cost: 0},
			},
		}
		hb := app.NewHandler([]byte(mustMarshalScenario(c, big)))
		rb := doRequest(t, hb, "POST", "/api/decode", `{"keys":"`+strings.Repeat("a", 16)+`","k":1}`)
		c.Check(rb.status == 200, "2^16 branching stays under budget -> 200, got %d %s", rb.status, rb.text)
		cb := candidateMaps(c, rb)
		c.Check(len(cb) == 1, "k=1 returns one scalar-min output")
		if len(cb) == 1 {
			checkStr(c, cb[0], "text", strings.Repeat("乙", 16), "all-乙 is scalar-min over 甲/乙")
			ss := segmentMaps(c, cb[0])
			c.Check(len(ss) == 16, "16 one-key segments, got %d", len(ss))
			if len(ss) == 16 {
				checkStr(c, ss[0], "id", "a-yi", "top rep uses 乙 entry")
				checkInt(c, ss[15], "end", 16, "last segment reaches end")
			}
		}

		// --- no complete segmentation -> 200 candidates=[] (no approximation) ---
		h := app.NewHandler([]byte(publicScenario))
		rz := doRequest(t, h, "POST", "/api/decode", `{"keys":"z","k":3}`)
		c.Check(rz.status == 200, "unknown key char -> 200")
		cz := candidateMaps(c, rz)
		c.Check(len(cz) == 0, "unknown code yields empty candidate list, got %d", len(cz))
		rac := doRequest(t, h, "POST", "/api/decode", `{"keys":"ac","k":3}`)
		c.Check(rac.status == 200 && len(candidateMaps(c, rac)) == 0,
			"partial coverage with no complete segmentation -> []")

		// --- invalid dictionaries are explained with 400; page stays up ---
		dupBG := app.Scenario{
			Keys: "ab", K: 3,
			Dictionary: []app.Entry{
				{ID: "a", Code: "a", Text: "山", Cost: 1},
			},
			Bigrams: []app.Bigram{
				{Previous: "<s>", Next: "山", Cost: 0},
				{Previous: "<s>", Next: "山", Cost: 1},
			},
		}
		badDocs := map[string]string{
			"malformed-json":        `{this is not json`,
			"uppercase-code":        `{"keys":"ab","k":3,"dictionary":[{"id":"x","code":"AB","text":"山河","cost":1}],"bigrams":[],"defaultBigram":0}`,
			"code-too-long":         `{"keys":"ab","k":3,"dictionary":[{"id":"x","code":"abcdefghi","text":"山河","cost":1}],"bigrams":[],"defaultBigram":0}`,
			"cost-overflow":         `{"keys":"ab","k":3,"dictionary":[{"id":"x","code":"ab","text":"山河","cost":1001}],"bigrams":[],"defaultBigram":0}`,
			"duplicate-id":          `{"keys":"ab","k":3,"dictionary":[{"id":"d","code":"a","text":"山","cost":1},{"id":"d","code":"b","text":"河","cost":1}],"bigrams":[],"defaultBigram":0}`,
			"duplicate-bigram":      mustMarshalScenario(c, dupBG),
			"default-cost-overflow": `{"keys":"ab","k":3,"dictionary":[],"bigrams":[],"defaultBigram":1001}`,
			"k-overflow":            `{"keys":"ab","k":21,"dictionary":[],"bigrams":[],"defaultBigram":0}`,
			"keys-invalid":          `{"keys":"AB","k":3,"dictionary":[],"bigrams":[],"defaultBigram":0}`,
		}
		for name, doc := range badDocs {
			bh := app.NewHandler([]byte(doc))
			rd := doRequest(t, bh, "POST", "/api/decode", `{"keys":"ab","k":3}`)
			c.Check(rd.status == http.StatusBadRequest, "bad dictionary %s -> decode 400 got %d (%s)", name, rd.status, rd.text)
			c.Check(rd.json != nil && rd.json["error"] != nil, "bad dictionary %s error code present", name)
			rs := doRequest(t, bh, "GET", "/api/state", "")
			c.Check(rs.status == http.StatusBadRequest, "bad dictionary %s -> state 400 got %d", name, rs.status)
			pg := doRequest(t, bh, "GET", "/", "")
			c.Check(pg.status == http.StatusOK && strings.Contains(pg.text, "候选路径观察台"),
				"bad dictionary %s still serves the page so the error can be explained in UI", name)
		}
		// /input is the raw material entry and itself rejects non-JSON.
		badInput := app.NewHandler([]byte(`{not json`))
		ri := doRequest(t, badInput, "GET", "/input", "")
		c.Check(ri.status == http.StatusBadRequest, "/input on invalid JSON -> 400, got %d", ri.status)
		goodInput := doRequest(t, h, "GET", "/input", "")
		c.Check(goodInput.status == 200 && json.Valid([]byte(goodInput.text)), "/input serves valid JSON for valid scenario")

		// --- malformed / out-of-range request bodies -> 400 ---
		badBodies := map[string]string{
			"decode-malformed":  `{"keys":`,
			"decode-k-zero":     `{"keys":"ab","k":0}`,
			"decode-k-high":     `{"keys":"ab","k":21}`,
			"decode-k-type":     `{"keys":"ab","k":"3"}`,
			"decode-keys-long":  `{"keys":"` + strings.Repeat("a", 17) + `","k":3}`,
			"decode-keys-chars": `{"keys":"a1","k":3}`,
			"confirm-missing":   `{"revision":0}`,
			"unconfirm-missing": `{}`,
			"put-malformed":     `not-json`,
		}
		for name, body := range badBodies {
			var method, target string
			switch {
			case strings.HasPrefix(name, "confirm"):
				method, target = "POST", "/api/confirm"
			case strings.HasPrefix(name, "unconfirm"):
				method, target = "POST", "/api/unconfirm"
			case strings.HasPrefix(name, "put"):
				method, target = "PUT", "/api/keys"
			default:
				method, target = "POST", "/api/decode"
			}
			rr := doRequest(t, h, method, target, body)
			c.Check(rr.status == http.StatusBadRequest, "%s -> 400 got %d body=%s", name, rr.status, rr.text)
		}

		// --- routing / methods ---
		nf := doRequest(t, h, "GET", "/api/unknown", "")
		c.Check(nf.status == http.StatusNotFound, "unknown API route -> 404, got %d", nf.status)
		wrongMethod := doRequest(t, h, "POST", "/api/state", `{}`)
		c.Check(wrongMethod.status == http.StatusMethodNotAllowed, "POST /api/state -> 405, got %d", wrongMethod.status)
		putDecode := doRequest(t, h, "PUT", "/api/decode", `{"keys":"ab","k":3}`)
		c.Check(putDecode.status == http.StatusMethodNotAllowed, "PUT /api/decode -> 405, got %d", putDecode.status)
	})
}
