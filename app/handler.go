package app

import (
	"encoding/json"
	"io"
	"net/http"
	"sync"

	"taskapp/web"
)

// PoseResponse is the POST /pose payload.
type PoseResponse struct {
	Version       int        `json:"version"`
	Theta         float64    `json:"theta"`
	SegmentID     string     `json:"segmentId"`
	Lift          float64    `json:"lift"`
	D1            float64    `json:"d1"`
	D2            float64    `json:"d2"`
	Pitch         [2]float64 `json:"pitch"`
	Normal        [2]float64 `json:"normal"`
	Profile       [2]float64 `json:"profile"`
	PressureAngle float64    `json:"pressureAngle"`
	Curvature     float64    `json:"curvature"`
	Margin        float64    `json:"margin"`
}

type poseRequest struct {
	Theta *float64 `json:"theta"`
}

type stepRequest struct {
	DisplayStep *float64 `json:"displayStep"`
	Step        *float64 `json:"step"`
}

// Handler is the thread-safe application handler. The current valid project
// and its version are swapped atomically only after a full successful
// validation/rebuild; a failed POST leaves the old project and version intact.
type Handler struct {
	mu       sync.RWMutex
	rawInput []byte
	model    *Model
	version  int
	initErr  *FieldError
}

// NewHandler creates a version=1 valid project from the raw input bytes
// (data/scenario.json shape). The returned handler also serves the interactive
// page and the read-only /input raw entry.
func NewHandler(input []byte) http.Handler {
	h := &Handler{rawInput: append([]byte(nil), input...)}
	m, ferr := ParseAndBuild(input)
	if ferr != nil {
		h.initErr = ferr
	} else {
		h.model = m
		h.version = 1
	}
	mux := http.NewServeMux()
	mux.HandleFunc("GET /input", h.handleInput)
	mux.HandleFunc("GET /project", h.handleGetProject)
	mux.HandleFunc("POST /project", h.handlePostProject)
	mux.HandleFunc("POST /pose", h.handlePose)
	mux.HandleFunc("POST /analyze", h.handleAnalyze)
	mux.HandleFunc("POST /export", h.handleExport)
	mux.HandleFunc("GET /", h.handleIndex)
	return mux
}

func writeJSON(w http.ResponseWriter, code int, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.WriteHeader(code)
	_ = json.NewEncoder(w).Encode(v)
}

func writeFieldError(w http.ResponseWriter, ferr *FieldError) {
	writeJSON(w, http.StatusUnprocessableEntity, map[string]any{"error": ferr})
}

func (h *Handler) current() (*Model, int) {
	h.mu.RLock()
	defer h.mu.RUnlock()
	return h.model, h.version
}

// GET /input — the original raw material bytes, read-only.
func (h *Handler) handleInput(w http.ResponseWriter, r *http.Request) {
	h.mu.RLock()
	raw := append([]byte(nil), h.rawInput...)
	h.mu.RUnlock()
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	_, _ = w.Write(raw)
}

// GET /project -> {version, project}
func (h *Handler) handleGetProject(w http.ResponseWriter, r *http.Request) {
	h.mu.RLock()
	defer h.mu.RUnlock()
	if h.model == nil {
		writeFieldError(w, h.initErr)
		return
	}
	writeJSON(w, http.StatusOK, map[string]any{"version": h.version, "project": h.model.Project})
}

// POST /project — validate and rebuild the whole motion; success replaces and
// increments version; failure returns 422 without touching the old state.
func (h *Handler) handlePostProject(w http.ResponseWriter, r *http.Request) {
	body, err := io.ReadAll(io.LimitReader(r.Body, 8<<20))
	if err != nil {
		writeFieldError(w, fe("request.read_failed", "读取请求体失败: "+err.Error()))
		return
	}
	m, ferr := ParseAndBuild(body)
	if ferr != nil {
		writeFieldError(w, ferr)
		return
	}
	h.mu.Lock()
	h.model = m
	h.version++
	version := h.version
	h.mu.Unlock()
	writeJSON(w, http.StatusOK, map[string]any{"version": version, "project": m.Project})
}

func poseResponse(m *Model, version int, theta float64, g Geometry) PoseResponse {
	return PoseResponse{
		Version:       version,
		Theta:         theta,
		SegmentID:     g.SegmentID,
		Lift:          g.Lift,
		D1:            g.D1,
		D2:            g.D2,
		Pitch:         g.Pitch,
		Normal:        g.Normal,
		Profile:       g.Profile,
		PressureAngle: g.PressureAngle,
		Curvature:     g.Curvature,
		Margin:        g.Margin,
	}
}

// POST /pose {theta}
func (h *Handler) handlePose(w http.ResponseWriter, r *http.Request) {
	var req poseRequest
	body, _ := io.ReadAll(io.LimitReader(r.Body, 1<<20))
	if err := json.Unmarshal(body, &req); err != nil {
		writeFieldError(w, fe("request.invalid_json", "pose 请求体不是合法 JSON: "+err.Error()))
		return
	}
	if req.Theta == nil {
		writeFieldError(w, fe("pose.theta_required", "必须提供 theta").withPath("theta"))
		return
	}
	theta := *req.Theta
	if !finite(theta) || theta < 0 || theta > TwoPi {
		writeFieldError(w, fe("pose.theta_invalid", "theta 必须是 [0, 2*pi] 内的有限数").withPath("theta"))
		return
	}
	m, version := h.current()
	if m == nil {
		writeFieldError(w, h.initErr)
		return
	}
	g := m.EvaluateAt(theta)
	writeJSON(w, http.StatusOK, poseResponse(m, version, theta, g))
}

func validateStep(v *float64, name string, def float64) (float64, *FieldError) {
	if v == nil {
		return def, nil
	}
	s := *v
	if !finite(s) || s < 0.001 || s > 1 {
		return 0, fe("request.step_invalid", name+" 必须在 [0.001, 1] 内").withPath(name)
	}
	return s, nil
}

// POST /analyze {displayStep}
func (h *Handler) handleAnalyze(w http.ResponseWriter, r *http.Request) {
	var req stepRequest
	body, _ := io.ReadAll(io.LimitReader(r.Body, 1<<20))
	if err := json.Unmarshal(body, &req); err != nil {
		writeFieldError(w, fe("request.invalid_json", "analyze 请求体不是合法 JSON: "+err.Error()))
		return
	}
	step, ferr := validateStep(req.DisplayStep, "displayStep", 0.02)
	if ferr != nil {
		writeFieldError(w, ferr)
		return
	}
	m, version := h.current()
	if m == nil {
		writeFieldError(w, h.initErr)
		return
	}
	a := Analyze(m)
	grid := AngleGrid(step, &m.Project)
	samples := make([]PoseResponse, 0, len(grid))
	for _, t := range grid {
		samples = append(samples, poseResponse(m, version, t, m.EvaluateAt(t)))
	}
	writeJSON(w, http.StatusOK, map[string]any{
		"version":          version,
		"maxAbsPressure":   a.MaxAbsPressure,
		"minCurvature":     a.MinCurvature,
		"minMargin":        a.MinMargin,
		"status":           a.Status,
		"pressureExceeded": a.PressureExceeded,
		"segments":         a.Segments,
		"displayStep":      step,
		"samples":          samples,
	})
}

// POST /export {step}
func (h *Handler) handleExport(w http.ResponseWriter, r *http.Request) {
	var req stepRequest
	body, _ := io.ReadAll(io.LimitReader(r.Body, 1<<20))
	if err := json.Unmarshal(body, &req); err != nil {
		writeFieldError(w, fe("request.invalid_json", "export 请求体不是合法 JSON: "+err.Error()))
		return
	}
	step, ferr := validateStep(req.Step, "step", 0.02)
	if ferr != nil {
		writeFieldError(w, ferr)
		return
	}
	m, version := h.current()
	if m == nil {
		writeFieldError(w, h.initErr)
		return
	}
	writeJSON(w, http.StatusOK, ExportContour(m, version, step))
}

// GET / and /index.html serve the embedded interactive page.
func (h *Handler) handleIndex(w http.ResponseWriter, r *http.Request) {
	if r.URL.Path != "/" && r.URL.Path != "/index.html" {
		http.NotFound(w, r)
		return
	}
	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	_, _ = w.Write(web.IndexHTML)
}
