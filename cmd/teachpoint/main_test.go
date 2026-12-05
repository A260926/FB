package main

import (
	"bytes"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"path/filepath"
	"strings"
	"testing"

	"teachpoint/internal/project"
	"teachpoint/internal/transform"
)

// newTestHarness builds a server backed by a temp project file and
// returns a request helper. It uses httptest.ResponseRecorder rather
// than httptest.NewServer so no TCP port has to be bound.
func newTestHarness(t *testing.T) (*server, *http.ServeMux, string) {
	t.Helper()
	proj := &project.Project{
		SchemaVersion: project.SchemaVersion,
		ID:            "http-test", Title: "http test", Units: project.UnitMillimeters,
		Frames: []project.Frame{{
			ID: "w", Name: "workpiece",
			Base: transform.Transform{P: transform.Vec3{X: 100}, Q: transform.Quat{W: 1}},
		}},
		Tools: []project.Tool{{ID: "tool", Name: "tool", Tip: transform.Transform{P: transform.Vec3{Z: 50}, Q: transform.Quat{W: 1}}}},
		Points: []project.Point{{
			ID: "pt", Name: "pt", FrameID: "w", ToolID: "tool",
			Pose: transform.Transform{P: transform.Vec3{X: 10}, Q: transform.Quat{W: 1}},
		}},
		Paths: []project.Path{{ID: "path", PointIDs: []string{"pt"}, SegmentsPerSample: 4}},
	}
	path := filepath.Join(t.TempDir(), "project.json")
	if err := project.Save(proj, path); err != nil {
		t.Fatal(err)
	}
	s := &server{
		proj: proj, dataPath: path,
		webRoot: filepath.Join("..", "..", "web"),
	}
	return s, s.routes(), path
}

func doJSON(t *testing.T, mux *http.ServeMux, method, target string, body any) (int, map[string]any) {
	t.Helper()
	var buf bytes.Buffer
	if body != nil {
		if err := json.NewEncoder(&buf).Encode(body); err != nil {
			t.Fatal(err)
		}
	}
	req := httptest.NewRequest(method, target, &buf)
	req.Header.Set("Content-Type", "application/json")
	rec := httptest.NewRecorder()
	mux.ServeHTTP(rec, req)
	var out map[string]any
	_ = json.Unmarshal(rec.Body.Bytes(), &out)
	return rec.Code, out
}

func TestHTTPStateAndSamples(t *testing.T) {
	_, mux, _ := newTestHarness(t)

	status, body := doJSON(t, mux, http.MethodGet, "/api/state", nil)
	if status != http.StatusOK {
		t.Fatalf("GET state status = %d", status)
	}
	if body["id"] != "http-test" {
		t.Fatalf("unexpected body: %v", body)
	}

	// A single-point path cannot be sampled: endpoint must report 400
	// rather than inventing a trajectory.
	status, _ = doJSON(t, mux, http.MethodGet, "/api/path/path/samples", nil)
	if status != http.StatusBadRequest {
		t.Fatalf("samples status = %d, want 400", status)
	}
}

func TestHTTPRecalibrationTwoModes(t *testing.T) {
	newBase := transform.Transform{P: transform.Vec3{X: 120}, Q: transform.Quat{W: 1}}

	// Mode 1: keep world pose.
	_, mux, _ := newTestHarness(t)
	status, body := doJSON(t, mux, http.MethodPost, "/api/recalibrate", map[string]any{
		"frameId": "w", "mode": project.ModeKeepWorld, "newBase": newBase,
	})
	if status != http.StatusOK {
		t.Fatalf("keep_world status = %d body=%v", status, body)
	}
	result := body["result"].(map[string]any)
	if result["mode"] != project.ModeKeepWorld {
		t.Fatalf("mode = %v", result["mode"])
	}
	proj := body["project"].(map[string]any)
	pp := proj["points"].([]any)[0].(map[string]any)["pose"].(map[string]any)["p"].(map[string]any)
	if mathAbs(pp["x"].(float64)-(-10)) > 1e-9 {
		t.Fatalf("keep_world local x = %v, want -10", pp["x"])
	}

	// Mode 2: move with frame on a fresh harness.
	_, mux2, _ := newTestHarness(t)
	status, body = doJSON(t, mux2, http.MethodPost, "/api/recalibrate", map[string]any{
		"frameId": "w", "mode": project.ModeMoveWithFrame, "newBase": newBase,
	})
	if status != http.StatusOK {
		t.Fatalf("move_with_frame status = %d body=%v", status, body)
	}
	if body["result"].(map[string]any)["mode"] != project.ModeMoveWithFrame {
		t.Fatal("wrong mode recorded")
	}
	pp = body["project"].(map[string]any)["points"].([]any)[0].(map[string]any)["pose"].(map[string]any)["p"].(map[string]any)
	if mathAbs(pp["x"].(float64)-10) > 1e-9 {
		t.Fatalf("move_with_frame local x = %v, want 10 (untouched)", pp["x"])
	}

	// Any other mode string is rejected; the two semantics cannot be
	// merged through an implicit default.
	status, _ = doJSON(t, mux2, http.MethodPost, "/api/recalibrate", map[string]any{
		"frameId": "w", "mode": "whatever", "newBase": newBase,
	})
	if status != http.StatusBadRequest {
		t.Fatalf("invalid mode status = %d, want 400", status)
	}
}

func TestHTTPSavePersists(t *testing.T) {
	_, mux, path := newTestHarness(t)
	status, _ := doJSON(t, mux, http.MethodPost, "/api/save", nil)
	if status != http.StatusOK {
		t.Fatalf("save status = %d", status)
	}
	loaded, err := project.Load(path)
	if err != nil {
		t.Fatal(err)
	}
	if loaded.ID != "http-test" || len(loaded.Points) != 1 {
		t.Fatalf("persisted project mismatch: %+v", loaded)
	}
}

func TestHTTPSamplesWithTwoPoints(t *testing.T) {
	s, mux, _ := newTestHarness(t)

	// Add a second point through the same validation path the UI uses.
	s.mu.Lock()
	s.proj.Points = append(s.proj.Points, project.Point{
		ID: "pt2", Name: "pt2", FrameID: "w", ToolID: "tool",
		Pose: transform.Transform{P: transform.Vec3{X: 60, Y: 20}, Q: transform.Quat{W: 1}},
	})
	s.proj.Paths[0].PointIDs = append(s.proj.Paths[0].PointIDs, "pt2")
	s.mu.Unlock()

	status, body := doJSON(t, mux, http.MethodGet, "/api/path/path/samples", nil)
	if status != http.StatusOK {
		t.Fatalf("samples status = %d body=%v", status, body)
	}
	samples := body["samples"].([]any)
	// 4 segments per segment + 1 endpoint.
	if len(samples) != 5 {
		t.Fatalf("samples = %d, want 5", len(samples))
	}
	first := samples[0].(map[string]any)
	if first["tip"] == nil || first["flange"] == nil {
		t.Fatal("sample missing tip or flange trajectory")
	}
}

func TestHTTPRejectsInvalidDocument(t *testing.T) {
	_, mux, _ := newTestHarness(t)
	bad := map[string]any{"schemaVersion": 99, "id": "x", "units": "mm"}
	status, _ := doJSON(t, mux, http.MethodPut, "/api/state", bad)
	if status != http.StatusBadRequest {
		t.Fatalf("PUT invalid document status = %d, want 400", status)
	}
}

func TestHTTPServesStaticApp(t *testing.T) {
	_, mux, _ := newTestHarness(t)

	req := httptest.NewRequest(http.MethodGet, "/", nil)
	rec := httptest.NewRecorder()
	mux.ServeHTTP(rec, req)
	if rec.Code != http.StatusOK {
		t.Fatalf("GET / status = %d", rec.Code)
	}
	if ct := rec.Header().Get("Content-Type"); !strings.HasPrefix(ct, "text/html") {
		t.Fatalf("GET / content-type = %q", ct)
	}
	if !bytes.Contains(rec.Body.Bytes(), []byte("glcanvas")) {
		t.Fatal("served index is missing the WebGL canvas")
	}

	req = httptest.NewRequest(http.MethodGet, "/js/app.js", nil)
	rec = httptest.NewRecorder()
	mux.ServeHTTP(rec, req)
	if rec.Code != http.StatusOK {
		t.Fatalf("GET /js/app.js status = %d", rec.Code)
	}
}

func mathAbs(x float64) float64 {
	if x < 0 {
		return -x
	}
	return x
}
