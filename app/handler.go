package app

import (
	"encoding/json"
	"errors"
	"net/http"
	"strconv"
	"strings"
	"sync"
	"unicode/utf8"

	"taskapp/starter"
)

// Handler serves the API, the read-only /input material and the embedded
// interactive page. One Handler owns exactly one mutable session, whose
// initial keys/k come from the scenario document passed to NewHandler.
type Handler struct {
	scn     *Scenario
	dec     *decoder
	loadErr error
	input   []byte
	mux     *http.ServeMux

	mu        sync.Mutex
	revision  int
	keys      string
	k         int
	committed string
	context   string
	history   []confirmRecord
}

// confirmRecord is the snapshot needed to undo one confirmation: the
// committed text/context that preceded it and the raw key codes that the
// confirmed prefix consumed (these are prepended back on unconfirm).
type confirmRecord struct {
	committedBefore string
	contextBefore   string
	consumedKeys    string
}

// NewHandler builds the application handler from the raw scenario bytes
// (the same document exposed at GET /input). Invalid dictionary documents
// do not panic: the page and /input stay reachable while every decoding
// API answers HTTP 400 with the validation reason.
func NewHandler(input []byte) http.Handler {
	h := &Handler{input: append([]byte(nil), input...)}
	scn, err := ParseScenario(h.input)
	if err != nil {
		h.loadErr = err
	} else {
		h.scn = scn
		h.dec = newDecoder(scn)
		h.keys = scn.Keys
		h.k = scn.K
		h.context = StartContext
	}

	mux := http.NewServeMux()
	mux.HandleFunc("GET /{$}", h.handlePage)
	mux.HandleFunc("GET /index.html", h.handlePage)
	// Preserve the read-only raw input entry point from the starter.
	mux.Handle("/input", starter.NewReader(h.input))
	mux.HandleFunc("GET /api/state", h.handleState)
	mux.HandleFunc("POST /api/decode", h.handleDecode)
	mux.HandleFunc("PUT /api/keys", h.handlePutKeys)
	mux.HandleFunc("POST /api/confirm", h.handleConfirm)
	mux.HandleFunc("POST /api/unconfirm", h.handleUnconfirm)
	h.mux = mux
	return h
}

// ServeHTTP implements http.Handler.
func (h *Handler) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	h.mux.ServeHTTP(w, r)
}

// stateView is the session snapshot returned by GET /api/state and by
// the mutating session endpoints where a full snapshot is convenient.
type stateView struct {
	Revision  int    `json:"revision"`
	Keys      string `json:"keys"`
	K         int    `json:"k"`
	Committed string `json:"committed"`
	Context   string `json:"context"`
}

// mutationView is the exact contract payload for confirm/unconfirm.
type mutationView struct {
	Revision  int    `json:"revision"`
	Committed string `json:"committed"`
	Keys      string `json:"keys"`
	Context   string `json:"context"`
}

func (h *Handler) snapshotLocked() stateView {
	return stateView{
		Revision:  h.revision,
		Keys:      h.keys,
		K:         h.k,
		Committed: h.committed,
		Context:   h.context,
	}
}

func (h *Handler) mutationViewLocked() mutationView {
	return mutationView{
		Revision:  h.revision,
		Committed: h.committed,
		Keys:      h.keys,
		Context:   h.context,
	}
}

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(v)
}

func writeError(w http.ResponseWriter, status int, code, message string) {
	writeJSON(w, status, map[string]string{"error": code, "message": message})
}

// decodeBody decodes one bounded JSON request body.
func decodeBody(w http.ResponseWriter, r *http.Request, dst any) bool {
	r.Body = http.MaxBytesReader(w, r.Body, 1<<16)
	dec := json.NewDecoder(r.Body)
	if err := dec.Decode(dst); err != nil {
		writeError(w, http.StatusBadRequest, "invalid_json", "请求体不是合法 JSON: "+err.Error())
		return false
	}
	return true
}

func (h *Handler) handlePage(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(http.StatusOK)
	_, _ = w.Write(indexHTML)
}

func (h *Handler) handleState(w http.ResponseWriter, r *http.Request) {
	if h.loadErr != nil {
		writeError(w, http.StatusBadRequest, "invalid_dictionary", h.loadErr.Error())
		return
	}
	h.mu.Lock()
	defer h.mu.Unlock()
	writeJSON(w, http.StatusOK, h.snapshotLocked())
}

type decodeRequest struct {
	Keys    string `json:"keys"`
	K       *int   `json:"k"`
	Context string `json:"context"`
}

func (h *Handler) handleDecode(w http.ResponseWriter, r *http.Request) {
	if h.loadErr != nil {
		writeError(w, http.StatusBadRequest, "invalid_dictionary", h.loadErr.Error())
		return
	}
	var req decodeRequest
	if !decodeBody(w, r, &req) {
		return
	}
	if !ValidKeys(req.Keys) {
		writeError(w, http.StatusBadRequest, "invalid_request",
			"keys 必须是 0..16 个 a-z 原始按键字符（收到 "+strconv.Itoa(len(req.Keys))+" 个字符）")
		return
	}
	k := h.k
	if req.K != nil {
		k = *req.K
	}
	if k < 1 || k > maxK {
		writeError(w, http.StatusBadRequest, "invalid_request", "k 必须是 1..20 的整数")
		return
	}
	context := req.Context
	if context == "" {
		context = StartContext
	}
	if !utf8.ValidString(context) {
		writeError(w, http.StatusBadRequest, "invalid_request", "context 必须是合法 Unicode 字符串")
		return
	}

	candidates, err := h.dec.Decode(req.Keys, k, context)
	if errors.Is(err, ErrTooComplex) {
		// Exact contract payload: no truncated results.
		writeJSON(w, http.StatusUnprocessableEntity, map[string]string{"error": "too_complex"})
		return
	}
	if err != nil {
		writeError(w, http.StatusBadRequest, "invalid_request", err.Error())
		return
	}
	writeJSON(w, http.StatusOK, map[string]any{"candidates": candidates})
}

type keysRequest struct {
	Revision *int   `json:"revision"`
	Keys     string `json:"keys"`
}

func (h *Handler) handlePutKeys(w http.ResponseWriter, r *http.Request) {
	if h.loadErr != nil {
		writeError(w, http.StatusBadRequest, "invalid_dictionary", h.loadErr.Error())
		return
	}
	var req keysRequest
	if !decodeBody(w, r, &req) {
		return
	}
	if !ValidKeys(req.Keys) {
		writeError(w, http.StatusBadRequest, "invalid_request",
			"keys 必须是 0..16 个 a-z 原始按键字符")
		return
	}
	h.mu.Lock()
	defer h.mu.Unlock()
	rev := 0
	if req.Revision != nil {
		rev = *req.Revision
	}
	if rev != h.revision {
		writeError(w, http.StatusConflict, "revision_conflict",
			"输入修订不匹配：请求 revision="+strconv.Itoa(rev)+"，当前 revision="+strconv.Itoa(h.revision)+"，会话未改变")
		return
	}
	h.keys = req.Keys
	h.revision++
	writeJSON(w, http.StatusOK, h.snapshotLocked())
}

type confirmRequest struct {
	Revision       *int `json:"revision"`
	CandidateIndex *int `json:"candidateIndex"`
	WordCount      *int `json:"wordCount"`
}

func (h *Handler) handleConfirm(w http.ResponseWriter, r *http.Request) {
	if h.loadErr != nil {
		writeError(w, http.StatusBadRequest, "invalid_dictionary", h.loadErr.Error())
		return
	}
	var req confirmRequest
	if !decodeBody(w, r, &req) {
		return
	}
	if req.Revision == nil || req.CandidateIndex == nil || req.WordCount == nil {
		writeError(w, http.StatusBadRequest, "invalid_request", "confirm 需要 revision、candidateIndex、wordCount 三个字段")
		return
	}

	h.mu.Lock()
	defer h.mu.Unlock()
	if *req.Revision != h.revision {
		writeError(w, http.StatusConflict, "revision_conflict",
			"确认被拒绝：请求 revision="+strconv.Itoa(*req.Revision)+" 与当前 revision="+strconv.Itoa(h.revision)+" 不匹配，会话未改变")
		return
	}

	// Re-determine the exact candidate from the CURRENT session input and
	// context. The client's candidateIndex is only an index into the list
	// this recomputation produces with the session k; a stale or edited
	// input can never confirm a path that crosses the new boundary.
	candidates, err := h.dec.Decode(h.keys, h.k, h.context)
	if errors.Is(err, ErrTooComplex) {
		writeJSON(w, http.StatusUnprocessableEntity, map[string]string{"error": "too_complex"})
		return
	}
	if err != nil {
		writeError(w, http.StatusBadRequest, "invalid_request", err.Error())
		return
	}
	idx := *req.CandidateIndex
	if idx < 0 || idx >= len(candidates) {
		writeError(w, http.StatusBadRequest, "candidate_out_of_range",
			"candidateIndex="+strconv.Itoa(idx)+" 不在当前输入的候选范围 0.."+strconv.Itoa(len(candidates)-1)+" 内，确认被拒绝")
		return
	}
	cand := candidates[idx]
	n := *req.WordCount
	if n < 1 || n > len(cand.Segments) {
		writeError(w, http.StatusBadRequest, "word_count_out_of_range",
			"wordCount="+strconv.Itoa(n)+" 超出该代表路径词条数 1.."+strconv.Itoa(len(cand.Segments))+"，确认被拒绝")
		return
	}

	prefix := cand.Segments[:n]
	lastEnd := prefix[len(prefix)-1].End
	if lastEnd < 0 || lastEnd > len(h.keys) {
		writeError(w, http.StatusBadRequest, "path_mismatch", "候选切分偏移与当前键串不一致，确认被拒绝")
		return
	}
	var codeBuilder, textBuilder strings.Builder
	for _, seg := range prefix {
		codeBuilder.WriteString(seg.Code)
		textBuilder.WriteString(seg.Text)
	}
	consumedKeys := h.keys[:lastEnd]
	if codeBuilder.String() != consumedKeys {
		writeError(w, http.StatusBadRequest, "path_mismatch",
			"候选前缀消费的键码与当前键串前缀不一致，确认被拒绝")
		return
	}

	// Save the complete pre-confirmation state for the explicit undo.
	h.history = append(h.history, confirmRecord{
		committedBefore: h.committed,
		contextBefore:   h.context,
		consumedKeys:    consumedKeys,
	})
	h.committed += textBuilder.String()
	h.context = prefix[len(prefix)-1].Text
	h.keys = h.keys[lastEnd:]
	h.revision++

	writeJSON(w, http.StatusOK, h.mutationViewLocked())
}

type unconfirmRequest struct {
	Revision *int `json:"revision"`
}

func (h *Handler) handleUnconfirm(w http.ResponseWriter, r *http.Request) {
	if h.loadErr != nil {
		writeError(w, http.StatusBadRequest, "invalid_dictionary", h.loadErr.Error())
		return
	}
	var req unconfirmRequest
	if !decodeBody(w, r, &req) {
		return
	}
	if req.Revision == nil {
		writeError(w, http.StatusBadRequest, "invalid_request", "unconfirm 需要 revision 字段")
		return
	}

	h.mu.Lock()
	defer h.mu.Unlock()
	if *req.Revision != h.revision {
		writeError(w, http.StatusConflict, "revision_conflict",
			"撤回被拒绝：请求 revision="+strconv.Itoa(*req.Revision)+" 与当前 revision="+strconv.Itoa(h.revision)+" 不匹配，会话未改变")
		return
	}
	if len(h.history) == 0 {
		writeError(w, http.StatusConflict, "no_confirmation", "当前没有可撤回的确认")
		return
	}

	rec := h.history[len(h.history)-1]
	h.history = h.history[:len(h.history)-1]
	// Prepend the codes consumed by that confirmation to the CURRENT
	// pending string, so edits made to the remaining suffix after the
	// confirmation are preserved.
	h.keys = rec.consumedKeys + h.keys
	h.committed = rec.committedBefore
	h.context = rec.contextBefore
	h.revision++

	writeJSON(w, http.StatusOK, h.mutationViewLocked())
}
