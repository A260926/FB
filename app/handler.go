package app

import (
	"encoding/json"
	"io"
	"net/http"
	"sync"
)

// Handler 为内存项目工作台：版本化项目 + 只读原始输入。
// 派生 K/S 不缓存，每次请求从当前标定现算。
type Handler struct {
	mu      sync.Mutex
	version int
	proj    *Project
	input   []byte
	loadErr *apiError
}

// NewHandler 以原始输入 JSON 创建 version=1 的内存项目。
// 输入非法时项目接口返回 422，/input 仍可读，POST /project 可修复。
func NewHandler(input []byte) http.Handler {
	h := &Handler{version: 1, input: append([]byte(nil), input...)}
	p := &Project{}
	if err := json.Unmarshal(input, p); err != nil {
		h.loadErr = &apiError{Code: "INVALID", Message: "输入 JSON 解析失败: " + err.Error(), Path: "$"}
	} else if aerr := validateProject(p); aerr != nil {
		h.loadErr = aerr
	} else {
		h.proj = p
	}
	mux := http.NewServeMux()
	mux.HandleFunc("GET /", h.servePage)
	mux.HandleFunc("GET /input", h.serveInput)
	mux.HandleFunc("GET /project", h.getProject)
	mux.HandleFunc("POST /project", h.postProject)
	mux.HandleFunc("POST /calibrate", h.postCalibrate)
	mux.HandleFunc("POST /evaluate", h.postEvaluate)
	mux.HandleFunc("POST /solve", h.postSolve)
	mux.HandleFunc("POST /apply", h.postApply)
	return mux
}

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(v)
}

func writeErr(w http.ResponseWriter, status int, e *apiError) {
	writeJSON(w, status, map[string]any{"error": e})
}

func readBody(w http.ResponseWriter, r *http.Request) ([]byte, *apiError) {
	body, err := io.ReadAll(http.MaxBytesReader(w, r.Body, 8<<20))
	if err != nil {
		return nil, &apiError{Code: "INVALID", Message: "请求体读取失败: " + err.Error(), Path: "$"}
	}
	return body, nil
}

// current 返回当前项目快照（调用方须持锁）。
func (h *Handler) current() (*Project, int, *apiError) {
	if h.loadErr != nil {
		return nil, h.version, h.loadErr
	}
	return h.proj, h.version, nil
}

func (h *Handler) servePage(w http.ResponseWriter, r *http.Request) {
	if r.URL.Path != "/" {
		http.NotFound(w, r)
		return
	}
	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	_, _ = w.Write(pageHTML)
}

// serveInput 只读原始输入入口，始终返回创建时的原材料字节。
func (h *Handler) serveInput(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	_, _ = w.Write(h.input)
}

func (h *Handler) getProject(w http.ResponseWriter, r *http.Request) {
	h.mu.Lock()
	defer h.mu.Unlock()
	p, v, aerr := h.current()
	if aerr != nil {
		writeErr(w, http.StatusUnprocessableEntity, aerr)
		return
	}
	writeJSON(w, http.StatusOK, map[string]any{"version": v, "project": p})
}

// postProject 以整个 project 为 body，完整校验与标定反演成功后替换并
// version+1；任何失败都不改动当前项目与版本。
func (h *Handler) postProject(w http.ResponseWriter, r *http.Request) {
	body, aerr := readBody(w, r)
	if aerr != nil {
		writeErr(w, http.StatusUnprocessableEntity, aerr)
		return
	}
	p := &Project{}
	if err := json.Unmarshal(body, p); err != nil {
		writeErr(w, http.StatusUnprocessableEntity, &apiError{Code: "INVALID", Message: "项目 JSON 解析失败: " + err.Error(), Path: "$"})
		return
	}
	if aerr := validateProject(p); aerr != nil {
		writeErr(w, http.StatusUnprocessableEntity, aerr)
		return
	}
	h.mu.Lock()
	h.proj = p
	h.loadErr = nil
	h.version++
	v := h.version
	h.mu.Unlock()
	writeJSON(w, http.StatusOK, map[string]any{"version": v, "project": p})
}

// postCalibrate 返回当前标定反演出的各波段 K/S，不修改项目。
func (h *Handler) postCalibrate(w http.ResponseWriter, r *http.Request) {
	h.mu.Lock()
	defer h.mu.Unlock()
	p, v, aerr := h.current()
	if aerr != nil {
		writeErr(w, http.StatusUnprocessableEntity, aerr)
		return
	}
	K, S, aerr := deriveKS(p)
	if aerr != nil {
		writeErr(w, http.StatusUnprocessableEntity, aerr)
		return
	}
	pigs := make([]map[string]any, len(p.Pigments))
	for i, pg := range p.Pigments {
		pigs[i] = map[string]any{"id": pg.ID, "K": K[i], "S": S[i]}
	}
	writeJSON(w, http.StatusOK, map[string]any{"version": v, "pigments": pigs})
}

// evalResponse 为 evaluate/solve 的响应；solve 额外带 units 与 feasibleCount。
type evalResponse struct {
	Version       int           `json:"version"`
	Reflectance   []float64     `json:"reflectance"`
	Illuminants   []illumResult `json:"illuminants"`
	WorstDeltaE   float64       `json:"worstDeltaE"`
	Cost          int           `json:"cost"`
	Units         []int         `json:"units,omitempty"`
	FeasibleCount *int          `json:"feasibleCount,omitempty"`
}

// postEvaluate 用临时份数与当前其余设置评估，不修改当前配方。
func (h *Handler) postEvaluate(w http.ResponseWriter, r *http.Request) {
	body, aerr := readBody(w, r)
	if aerr != nil {
		writeErr(w, http.StatusUnprocessableEntity, aerr)
		return
	}
	var req struct {
		Units []int `json:"units"`
	}
	if err := json.Unmarshal(body, &req); err != nil {
		writeErr(w, http.StatusUnprocessableEntity, &apiError{Code: "INVALID", Message: "请求 JSON 解析失败: " + err.Error(), Path: "$"})
		return
	}
	h.mu.Lock()
	defer h.mu.Unlock()
	p, v, aerr := h.current()
	if aerr != nil {
		writeErr(w, http.StatusUnprocessableEntity, aerr)
		return
	}
	if aerr := checkUnitsStructural(p, req.Units, "units"); aerr != nil {
		writeErr(w, http.StatusUnprocessableEntity, aerr)
		return
	}
	res, aerr := evaluateUnits(p, req.Units)
	if aerr != nil {
		writeErr(w, http.StatusUnprocessableEntity, aerr)
		return
	}
	writeJSON(w, http.StatusOK, evalResponse{
		Version: v, Reflectance: res.Reflectance, Illuminants: res.Illuminants,
		WorstDeltaE: res.WorstDeltaE, Cost: res.Cost,
	})
}

// postSolve 全局求解最优配方，仅预览：不改当前配方与版本。
func (h *Handler) postSolve(w http.ResponseWriter, r *http.Request) {
	h.mu.Lock()
	defer h.mu.Unlock()
	p, v, aerr := h.current()
	if aerr != nil {
		writeErr(w, http.StatusUnprocessableEntity, aerr)
		return
	}
	best, count, res, aerr := solveProject(p)
	if aerr != nil {
		writeErr(w, http.StatusUnprocessableEntity, aerr)
		return
	}
	writeJSON(w, http.StatusOK, evalResponse{
		Version: v, Reflectance: res.Reflectance, Illuminants: res.Illuminants,
		WorstDeltaE: res.WorstDeltaE, Cost: res.Cost, Units: best, FeasibleCount: &count,
	})
}

// postApply 确认候选：版本须等于当前且份数满足当前全部约束，
// 重新计算后只替换 recipe.units 并 version+1。过期 409，其他错误 422。
func (h *Handler) postApply(w http.ResponseWriter, r *http.Request) {
	body, aerr := readBody(w, r)
	if aerr != nil {
		writeErr(w, http.StatusUnprocessableEntity, aerr)
		return
	}
	var req struct {
		Version int   `json:"version"`
		Units   []int `json:"units"`
	}
	if err := json.Unmarshal(body, &req); err != nil {
		writeErr(w, http.StatusUnprocessableEntity, &apiError{Code: "INVALID", Message: "请求 JSON 解析失败: " + err.Error(), Path: "$"})
		return
	}
	h.mu.Lock()
	defer h.mu.Unlock()
	p, v, aerr := h.current()
	if aerr != nil {
		writeErr(w, http.StatusUnprocessableEntity, aerr)
		return
	}
	if req.Version != v {
		writeErr(w, http.StatusConflict, stale(req.Version, v))
		return
	}
	if aerr := checkUnitsFull(p, req.Units, "units"); aerr != nil {
		writeErr(w, http.StatusUnprocessableEntity, aerr)
		return
	}
	p.Recipe.Units = append([]int(nil), req.Units...)
	h.version++
	writeJSON(w, http.StatusOK, map[string]any{"version": h.version, "project": p})
}
