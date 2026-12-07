package main

import (
	"encoding/json"
	"net/http/httptest"
	"os"
	"strings"
	"testing"
)

type scenarioFile struct {
	Scenarios []struct {
		Name        string `json:"name"`
		Description string `json:"description"`
		Project     Project
		Request     struct {
			Target [][]*int `json:"target"`
			Locks  Locks    `json:"locks"`
		}
		Expect struct {
			Feasible          bool      `json:"feasible"`
			Cost              int       `json:"cost"`
			Proposal          *Proposal `json:"proposal"`
			Cloth             [][]int   `json:"cloth"`
			ReasonContains    string    `json:"reasonContains"`
			ContradictionRows []int     `json:"contradictionRows"`
		} `json:"expect"`
	} `json:"scenarios"`
}

// TestExampleScenarios 逐个验证 fixtures/examples.json 的五个交互样例，
// 每个样例都可独立复查（含锁定可实现、锁定无解、同代价候选、同综框矛盾、非方形）。
func TestExampleScenarios(t *testing.T) {
	raw, err := assets.ReadFile("fixtures/examples.json")
	if err != nil {
		t.Fatal(err)
	}
	var doc scenarioFile
	if err := json.Unmarshal(raw, &doc); err != nil {
		t.Fatal(err)
	}
	if len(doc.Scenarios) != 5 {
		t.Fatalf("want 5 scenarios, got %d", len(doc.Scenarios))
	}
	seen := map[string]bool{}
	for _, sc := range doc.Scenarios {
		seen[sc.Name] = true
		t.Run(sc.Name, func(t *testing.T) {
			base := sc.Project
			if err := validateProject(&base); err != nil {
				t.Fatalf("scenario project invalid: %v", err)
			}
			if err := validateSolveRequest(&base, sc.Request.Target, sc.Request.Locks); err != nil {
				t.Fatalf("scenario request invalid: %v", err)
			}
			sol, fail := solve(&base, sc.Request.Target, sc.Request.Locks)

			if !sc.Expect.Feasible {
				if fail == nil {
					t.Fatalf("expected infeasible, got solution %+v", sol)
				}
				if sol != nil {
					t.Fatal("infeasible scenario must not return a proposal")
				}
				if sc.Expect.ReasonContains != "" && !strings.Contains(fail.reason, sc.Expect.ReasonContains) {
					t.Fatalf("reason %q does not contain %q", fail.reason, sc.Expect.ReasonContains)
				}
				if len(sc.Expect.ContradictionRows) > 0 {
					if fmtSprint(fail.rows) != fmtSprint(sc.Expect.ContradictionRows) {
						t.Fatalf("contradiction rows = %v, want %v", fail.rows, sc.Expect.ContradictionRows)
					}
				}
				if len(fail.rows) == 0 {
					t.Fatal("infeasible scenario must list affected picks")
				}
				return
			}

			if fail != nil {
				t.Fatalf("expected feasible, got reason %q rows %v", fail.reason, fail.rows)
			}
			if sc.Expect.Cost != 0 && sol.Cost != sc.Expect.Cost {
				t.Fatalf("cost = %d, want %d", sol.Cost, sc.Expect.Cost)
			}
			if sc.Expect.Proposal != nil {
				if fmtSprint(sol.Proposal.Tieup) != fmtSprint(sc.Expect.Proposal.Tieup) ||
					fmtSprint(sol.Proposal.Treadling) != fmtSprint(sc.Expect.Proposal.Treadling) {
					t.Fatalf("proposal = %v / %v, want %v / %v",
						sol.Proposal.Tieup, sol.Proposal.Treadling,
						sc.Expect.Proposal.Tieup, sc.Expect.Proposal.Treadling)
				}
			}
			if sc.Expect.Cloth != nil {
				if fmtSprint(sol.Cloth) != fmtSprint(sc.Expect.Cloth) {
					t.Fatalf("cloth = %v, want %v", sol.Cloth, sc.Expect.Cloth)
				}
			}
			// 候选必须真实满足请求里的每个非 null 目标格与全部锁定。
			cand := cloneProject(&base)
			cand.Tieup, cand.Treadling = sol.Proposal.Tieup, sol.Proposal.Treadling
			cloth := computeCloth(cand)
			for i, row := range sc.Request.Target {
				for w, v := range row {
					if v != nil && cloth[i][w] != *v {
						t.Fatalf("cloth[%d][%d]=%d violates target %d", i, w, cloth[i][w], *v)
					}
				}
			}
			for _, lk := range sc.Request.Locks.Tieup {
				if sol.Proposal.Tieup[lk.Treadle][lk.Shaft] != lk.Value {
					t.Fatalf("proposal violates tieup lock %+v", lk)
				}
			}
			for _, lk := range sc.Request.Locks.Treadling {
				if sol.Proposal.Treadling[lk.Pick] != lk.Treadle {
					t.Fatalf("proposal violates treadling lock %+v", lk)
				}
			}
		})
	}
	for _, name := range []string{
		"lock-feasible", "locked-infeasible", "equal-cost-tie",
		"same-shaft-contradiction", "non-rectangular",
	} {
		if !seen[name] {
			t.Fatalf("missing scenario %s", name)
		}
	}
}

func fmtSprint(v any) string {
	b, err := json.Marshal(v)
	if err != nil {
		return ""
	}
	return string(b)
}

// TestEmbeddedFixturesPresent 保证交付包内嵌了页面与全部 fixture。
func TestEmbeddedFixturesPresent(t *testing.T) {
	for _, path := range []string{
		"web/index.html", "web/app.js", "web/model.js", "web/styles.css",
		"fixtures/project.json", "fixtures/examples.json", "fixtures/invalid-cases.json",
	} {
		if _, err := assets.ReadFile(path); err != nil {
			if os.IsNotExist(err) {
				t.Fatalf("embedded asset missing: %s", path)
			}
			t.Fatalf("read %s: %v", path, err)
		}
	}
}

// TestStaticAssetsServed 验证页面与原生静态资源经嵌入 FS 正常服务。
func TestStaticAssetsServed(t *testing.T) {
	h := newApp()
	for _, path := range []string{"/", "/app.js", "/model.js", "/styles.css"} {
		rec := httptest.NewRecorder()
		h.ServeHTTP(rec, httptest.NewRequest("GET", path, nil))
		if rec.Code != 200 {
			t.Fatalf("GET %s status = %d", path, rec.Code)
		}
		if rec.Body.Len() == 0 {
			t.Fatalf("GET %s returned empty body", path)
		}
	}
	idx := httptest.NewRecorder()
	h.ServeHTTP(idx, httptest.NewRequest("GET", "/", nil))
	if !strings.Contains(idx.Body.String(), "app.js") {
		t.Fatal("index page must load app.js")
	}
	unknown := httptest.NewRecorder()
	h.ServeHTTP(unknown, httptest.NewRequest("GET", "/api/nope", nil))
	if unknown.Code != 404 {
		t.Fatalf("unknown API path status = %d, want 404", unknown.Code)
	}
}

type invalidCasesFile struct {
	Cases []struct {
		Name           string   `json:"name"`
		TargetFirstRow []*int   `json:"target_first_row"`
		Target         [][]*int `json:"target"`
		Locks          Locks    `json:"locks"`
		Expected       string   `json:"expected"`
		ExpectedStatus int      `json:"expected_status"`
	} `json:"cases"`
}

// TestInvalidCasesFixture 按 fixtures/invalid-cases.json 自带的期望逐条验证。
func TestInvalidCasesFixture(t *testing.T) {
	raw, err := assets.ReadFile("fixtures/invalid-cases.json")
	if err != nil {
		t.Fatal(err)
	}
	var doc invalidCasesFile
	if err := json.Unmarshal(raw, &doc); err != nil {
		t.Fatal(err)
	}
	h := newApp()
	base := loadInitialProject()
	for _, c := range doc.Cases {
		t.Run(c.Name, func(t *testing.T) {
			if c.ExpectedStatus == 422 {
				rec := postJSON(t, h, "/api/solve", map[string]any{"target": c.Target, "locks": Locks{}})
				if rec.Code != 422 {
					t.Fatalf("status = %d, want 422", rec.Code)
				}
				return
			}
			target := cloneTarget(base.Target)
			if c.TargetFirstRow != nil {
				target[0] = c.TargetFirstRow
			}
			locks := c.Locks
			_, fail := solve(base, target, locks)
			if fail == nil {
				t.Fatalf("%s: expected infeasible", c.Name)
			}
			if !strings.Contains(fail.reason, c.Expected) {
				t.Fatalf("%s: reason %q does not contain %q", c.Name, fail.reason, c.Expected)
			}
		})
	}
}
