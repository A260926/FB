package main

import (
	"io/fs"
	"net/http/httptest"
	"strings"
	"testing"

	"drone-rehearsal/internal/server"
	"drone-rehearsal/internal/sim"
)

// TestEmbeddedProductionWiring 验证 main 包的 go:embed 资源与服务器装配
// 在不监听端口的情况下完整可用（沙箱可能禁止 bind，故用 ResponseRecorder）。
func TestEmbeddedProductionWiring(t *testing.T) {
	webFS, err := fs.Sub(webEmbed, "web")
	if err != nil {
		t.Fatalf("web embed sub: %v", err)
	}
	for _, p := range []string{
		"index.html", "instructor.html", "student.html", "replay.html",
		"assets/app.css", "assets/common.js", "assets/map.js",
		"assets/instructor.js", "assets/student.js", "assets/replay.js",
	} {
		if _, err := fs.Stat(webFS, p); err != nil {
			t.Errorf("内嵌前端缺少 %s: %v", p, err)
		}
	}

	scns, err := sim.LoadScenariosFS(scenarioEmbed, "scenarios")
	if err != nil {
		t.Fatalf("内嵌剧本加载: %v", err)
	}
	if len(scns) < 3 {
		t.Fatalf("内嵌剧本数量=%d", len(scns))
	}

	eng := sim.NewEngine(sim.DefaultConfig())
	srv := server.New(eng, scns, webFS)

	for _, page := range []string{"/", "/instructor.html", "/student.html", "/replay.html", "/assets/map.js"} {
		rec := httptest.NewRecorder()
		req := httptest.NewRequest("GET", page, nil)
		srv.Handler().ServeHTTP(rec, req)
		if rec.Code != 200 {
			t.Errorf("GET %s -> %d", page, rec.Code)
		}
	}

	rec := httptest.NewRecorder()
	req := httptest.NewRequest("GET", "/api/scenarios", nil)
	srv.Handler().ServeHTTP(rec, req)
	if rec.Code != 200 || !strings.Contains(rec.Body.String(), "case_return_link_fence") {
		t.Fatalf("剧本 API 异常 code=%d", rec.Code)
	}
}
