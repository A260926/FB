package app

import (
	"embed"
	"encoding/json"
	"net/http"
	"strings"
)

//go:embed web
var webFS embed.FS

// Handler bundles the parsed read-only scenario with its HTTP routes.
type Handler struct {
	raw      []byte
	scenario *Scenario
	parseErr error
	mux      *http.ServeMux
}

type layoutRequest struct {
	ABI       string `json:"abi"`
	Version   string `json:"version"`
	Type      string `json:"type"`
	TailCount *int   `json:"tailCount"`
}

type diffRequest struct {
	From layoutRef `json:"from"`
	To   layoutRef `json:"to"`
}

type layoutResponse struct {
	Size    int64                `json:"size"`
	Align   int64                `json:"align"`
	Fields  map[string]flatField `json:"fields"`
	Padding [][2]int64           `json:"padding"`
}

// NewHandler parses the manual scenario document once and returns the full
// service. Parse/validation errors surface on the first request rather than
// panicking, so callers always get a usable http.Handler.
func NewHandler(input []byte) http.Handler {
	h := &Handler{raw: input, mux: http.NewServeMux()}
	scen, err := parseScenario(input)
	h.scenario = scen
	h.parseErr = err

	h.mux.HandleFunc("/input", h.handleInput)
	h.mux.HandleFunc("/api/layout", h.handleLayout)
	h.mux.HandleFunc("/api/diff", h.handleDiff)
	h.mux.HandleFunc("/api/migrate", h.handleMigrate)
	h.mux.HandleFunc("/api/meta", h.handleMeta)
	h.mux.HandleFunc("/", h.handleIndex)
	return h
}

// ServeHTTP routes requests through the scenario-backed mux.
func (h *Handler) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	h.mux.ServeHTTP(w, r)
}

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(v)
}

func writeError(w http.ResponseWriter, status int, msg string) {
	writeJSON(w, status, map[string]string{"error": msg})
}

func (h *Handler) ready(w http.ResponseWriter) bool {
	if h.scenario == nil {
		writeError(w, http.StatusInternalServerError, "scenario document failed to parse: "+h.parseErr.Error())
		return false
	}
	return true
}

func (h *Handler) handleInput(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodGet {
		writeError(w, http.StatusMethodNotAllowed, "GET only")
		return
	}
	w.Header().Set("Content-Type", "application/json")
	_, _ = w.Write(h.raw)
}

func (h *Handler) handleIndex(w http.ResponseWriter, r *http.Request) {
	if r.URL.Path != "/" && r.URL.Path != "/index.html" {
		http.NotFound(w, r)
		return
	}
	page, err := webFS.ReadFile("web/index.html")
	if err != nil {
		http.Error(w, "page missing", http.StatusInternalServerError)
		return
	}
	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	_, _ = w.Write(page)
}

func (h *Handler) handleMeta(w http.ResponseWriter, r *http.Request) {
	if !h.ready(w) {
		return
	}
	if r.Method != http.MethodGet {
		writeError(w, http.StatusMethodNotAllowed, "GET only")
		return
	}
	type fieldMeta struct {
		ID       string `json:"id"`
		Name     string `json:"name"`
		Type     string `json:"type"`
		Bits     *int   `json:"bits,omitempty"`
		Count    *int   `json:"count,omitempty"`
		Flexible bool   `json:"flexible,omitempty"`
	}
	type typeMeta struct {
		Kind   string      `json:"kind"`
		Pack   *int        `json:"pack,omitempty"`
		Fields []fieldMeta `json:"fields"`
	}
	meta := map[string]any{
		"provenance": h.scenario.Provenance,
		"abis":       h.scenario.ABIs,
		"types":      h.scenario.Types,
		"versions":   map[string]map[string]typeMeta{},
	}
	vers := meta["versions"].(map[string]map[string]typeMeta)
	for ver, defs := range h.scenario.Versions {
		vers[ver] = map[string]typeMeta{}
		for name, td := range defs {
			tm := typeMeta{Kind: td.Kind, Pack: td.Pack}
			for _, f := range td.Fields {
				tm.Fields = append(tm.Fields, fieldMeta{ID: f.ID, Name: f.Name, Type: f.Type, Bits: f.Bits, Count: f.Count, Flexible: f.Flexible})
			}
			vers[ver][name] = tm
		}
	}
	writeJSON(w, http.StatusOK, meta)
}

func (h *Handler) handleLayout(w http.ResponseWriter, r *http.Request) {
	if !h.ready(w) {
		return
	}
	if r.Method != http.MethodPost {
		writeError(w, http.StatusMethodNotAllowed, "POST only")
		return
	}
	var req layoutRequest
	if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
		writeError(w, http.StatusBadRequest, "request body is not valid JSON: "+err.Error())
		return
	}
	abi, res, err := h.scenario.buildLayout(req.ABI, req.Version, req.Type)
	if err != nil {
		writeError(w, http.StatusBadRequest, err.Error())
		return
	}
	resp := layoutResponse{Size: res.root.size, Align: res.root.align, Fields: map[string]flatField{}, Padding: res.pads}
	for path, n := range res.fields {
		resp.Fields[path] = fieldLayout(n)
	}
	// Surface the ABI encoding model next to the layout so the UI can label
	// bit numbering and byte order without guessing.
	writeJSON(w, http.StatusOK, struct {
		layoutResponse
		ByteOrder string `json:"byteOrder"`
		BitOrder  string `json:"bitOrder"`
	}{resp, abi.ByteOrder, abi.BitOrder})
}

func (h *Handler) handleDiff(w http.ResponseWriter, r *http.Request) {
	if !h.ready(w) {
		return
	}
	if r.Method != http.MethodPost {
		writeError(w, http.StatusMethodNotAllowed, "POST only")
		return
	}
	var req diffRequest
	if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
		writeError(w, http.StatusBadRequest, "request body is not valid JSON: "+err.Error())
		return
	}
	_, oldRes, err := h.scenario.buildLayout(req.From.ABI, req.From.Version, req.From.Type)
	if err != nil {
		writeError(w, http.StatusBadRequest, err.Error())
		return
	}
	_, newRes, err := h.scenario.buildLayout(req.To.ABI, req.To.Version, req.To.Type)
	if err != nil {
		writeError(w, http.StatusBadRequest, err.Error())
		return
	}
	writeJSON(w, http.StatusOK, buildDiff(oldRes, newRes))
}

func (h *Handler) handleMigrate(w http.ResponseWriter, r *http.Request) {
	if !h.ready(w) {
		return
	}
	if r.Method != http.MethodPost {
		writeError(w, http.StatusMethodNotAllowed, "POST only")
		return
	}
	var req migrateRequest
	if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
		writeError(w, http.StatusBadRequest, "request body is not valid JSON: "+err.Error())
		return
	}
	req.FromUnion = normalizeSelections(req.FromUnion)
	req.ToUnion = normalizeSelections(req.ToUnion)
	resp, err := h.scenario.runMigrate(&req)
	if err != nil {
		writeError(w, http.StatusBadRequest, err.Error())
		return
	}
	writeJSON(w, http.StatusOK, resp)
}

// normalizeSelections tolerates nil maps and trims accidental whitespace.
func normalizeSelections(in map[string]string) map[string]string {
	if in == nil {
		return map[string]string{}
	}
	out := make(map[string]string, len(in))
	for k, v := range in {
		out[strings.TrimSpace(k)] = strings.TrimSpace(v)
	}
	return out
}
