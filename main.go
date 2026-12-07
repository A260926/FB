package main

import (
	"bufio"
	"embed"
	"encoding/json"
	"flag"
	"fmt"
	"io/fs"
	"log"
	"net"
	"net/http"
	"net/http/httptest"
	"os"
	"strings"
	"sync"
)

//go:embed web/* fixtures/project.json
var assets embed.FS

// App is the editable project state. Every mutation is performed on a clone
// and committed only after validation succeeds; a rejected request leaves the
// project and the history untouched.
type App struct {
	mu      sync.Mutex
	project *Project
	history *History
	rev     int
	persist string
}

func loadFixture() *Project {
	b, err := assets.ReadFile("fixtures/project.json")
	if err != nil {
		panic(err)
	}
	p, err := ParseProject(b)
	if err != nil {
		panic(err)
	}
	return p
}

func newApp() *App {
	app := &App{history: NewHistory(0)}
	if path := os.Getenv("APP_STATE"); path != "" {
		app.persist = path
		if raw, err := os.ReadFile(path); err == nil {
			var doc exportDocument
			if err := json.Unmarshal(raw, &doc); err != nil {
				log.Fatalf("invalid persisted state at %s: %v", path, err)
			}
			if doc.Project == nil {
				log.Fatalf("invalid persisted state at %s: missing project", path)
			}
			p, err := ParseProject(mustJSON(doc.Project))
			if err != nil {
				log.Fatalf("invalid persisted state at %s: %v", path, err)
			}
			app.project = p
			if doc.History != nil {
				if err := doc.History.Validate(); err != nil {
					log.Fatalf("invalid persisted history at %s: %v", path, err)
				}
				app.history = doc.History
			}
		}
	}
	if app.project == nil {
		app.project = loadFixture()
	}
	return app
}

// save writes the current project and history atomically. It is best effort:
// a filesystem failure is reported but never corrupts the live state.
func (a *App) save() {
	if a.persist == "" {
		return
	}
	raw, err := json.MarshalIndent(exportDocument{Project: a.project, History: a.history}, "", "  ")
	if err != nil {
		log.Printf("persist failed: %v", err)
		return
	}
	temp := a.persist + ".tmp"
	if err := os.WriteFile(temp, raw, 0o644); err != nil {
		log.Printf("persist failed: %v", err)
		return
	}
	if err := os.Rename(temp, a.persist); err != nil {
		log.Printf("persist failed: %v", err)
	}
}

func (a *App) mutate(kind string, fn func(p *Project) error) error {
	clone := a.project.clone()
	if err := fn(clone); err != nil {
		return err
	}
	if err := validateProject(clone); err != nil {
		return err
	}
	a.history.Record(kind, a.project, clone)
	a.project = clone
	a.rev++
	a.save()
	return nil
}

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.WriteHeader(status)
	enc := json.NewEncoder(w)
	enc.SetEscapeHTML(false)
	_ = enc.Encode(v)
}

func writeError(w http.ResponseWriter, status int, message string) {
	writeJSON(w, status, map[string]any{"error": message})
}

func decodeBody(r *http.Request, v any) error {
	dec := json.NewDecoder(r.Body)
	if err := dec.Decode(v); err != nil {
		return fmt.Errorf("invalid JSON body: %s", err.Error())
	}
	return nil
}

func (a *App) projectSnapshot() map[string]any {
	return map[string]any{
		"id":        a.project.ID,
		"format":    a.project.Format,
		"atoms":     a.project.Atoms,
		"proposals": a.project.Proposals,
		"comments":  a.project.Comments,
		"history": map[string]any{
			"canUndo": a.history.CanUndo(),
			"canRedo": a.history.CanRedo(),
			"undo":    a.history.UndoCount(),
			"redo":    a.history.RedoCount(),
			"rev":     a.rev,
		},
		"views": map[string]any{
			"original": BuildView(a.project, ViewOriginal),
			"final":    BuildView(a.project, ViewFinal),
			"review":   BuildView(a.project, ViewReview),
		},
	}
}

func (a *App) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	mux := http.NewServeMux()
	mux.HandleFunc("GET /api/project", a.handleProject)
	mux.HandleFunc("GET /api/export", a.handleExport)
	mux.HandleFunc("POST /api/import", a.handleImport)
	mux.HandleFunc("POST /api/revisions/{id}/accept", a.handleDecision(StatusAccepted))
	mux.HandleFunc("POST /api/revisions/{id}/reject", a.handleDecision(StatusRejected))
	mux.HandleFunc("POST /api/revisions", a.handleCreateProposal)
	mux.HandleFunc("POST /api/comments", a.handleCreateComment)
	mux.HandleFunc("PATCH /api/comments/{id}", a.handleUpdateComment)
	mux.HandleFunc("DELETE /api/comments/{id}", a.handleDeleteComment)
	mux.HandleFunc("POST /api/undo", a.handleUndo)
	mux.HandleFunc("POST /api/redo", a.handleRedo)
	mux.HandleFunc("/api/", func(w http.ResponseWriter, r *http.Request) {
		writeError(w, 404, "unknown API endpoint")
	})
	web, err := fs.Sub(assets, "web")
	if err != nil {
		panic(err)
	}
	mux.Handle("/", http.FileServer(http.FS(web)))
	mux.ServeHTTP(w, r)
}

func (a *App) handleProject(w http.ResponseWriter, r *http.Request) {
	a.mu.Lock()
	defer a.mu.Unlock()
	writeJSON(w, 200, a.projectSnapshot())
}

func (a *App) handleExport(w http.ResponseWriter, r *http.Request) {
	a.mu.Lock()
	defer a.mu.Unlock()
	if r.URL.Query().Get("format") == "document" {
		writeJSON(w, 200, exportDocument{Project: a.project, History: a.history})
		return
	}
	view := r.URL.Query().Get("view")
	mode := ViewFinal
	switch view {
	case "", "final":
		mode = ViewFinal
	case "original":
		mode = ViewOriginal
	case "review":
		mode = ViewReview
	default:
		writeError(w, 400, "invalid view at view (expected final, original or review)")
		return
	}
	v := BuildView(a.project, mode)
	if r.URL.Query().Get("full") == "1" {
		writeJSON(w, 200, v)
		return
	}
	writeJSON(w, 200, map[string]any{"text": v.Text, "comments": v.Comments})
}

type exportDocument struct {
	Project *Project `json:"project"`
	History *History `json:"history"`
}

func (a *App) handleImport(w http.ResponseWriter, r *http.Request) {
	var raw json.RawMessage
	if err := decodeBody(r, &raw); err != nil {
		writeError(w, 400, err.Error())
		return
	}
	var doc exportDocument
	if err := json.Unmarshal(raw, &doc); err != nil {
		writeError(w, 400, jsonDecodeError(err).Error())
		return
	}
	var projectRaw []byte
	if doc.Project != nil {
		projectRaw = mustJSON(doc.Project)
	} else {
		// Also accept a bare project document, which is the shape of
		// fixtures/project.json.
		projectRaw = raw
	}
	// Full validation happens here, before anything is installed.
	candidate, err := ParseProject(projectRaw)
	if err != nil {
		writeError(w, 400, err.Error())
		return
	}
	hist := NewHistory(0)
	if doc.Project != nil && doc.History != nil {
		if err := doc.History.Validate(); err != nil {
			writeError(w, 400, err.Error())
			return
		}
		hist = doc.History
	}
	a.mu.Lock()
	defer a.mu.Unlock()
	a.project = candidate
	a.history = hist
	a.rev++
	a.save()
	writeJSON(w, 200, a.projectSnapshot())
}

func mustJSON(v any) []byte {
	b, err := json.Marshal(v)
	if err != nil {
		panic(err)
	}
	return b
}

func (a *App) handleDecision(status string) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		id := r.PathValue("id")
		var body map[string]any
		if r.ContentLength != 0 {
			if err := decodeBody(r, &body); err != nil {
				writeError(w, 400, err.Error())
				return
			}
		}
		a.mu.Lock()
		defer a.mu.Unlock()
		if _, ok := findProposal(a.project, id); !ok {
			writeError(w, 404, fmt.Sprintf("unknown proposal at revisions.%s", id))
			return
		}
		kind := "accept " + id
		if status == StatusRejected {
			kind = "reject " + id
		}
		err := a.mutate(kind, func(p *Project) error {
			cloneProp, _ := findProposal(p, id)
			if cloneProp == nil {
				return &DecisionError{Status: 404, Message: fmt.Sprintf("unknown proposal at revisions.%s", id)}
			}
			if status == StatusAccepted {
				return applyAccept(p, cloneProp)
			}
			return applyReject(cloneProp)
		})
		if err != nil {
			if de, ok := err.(*DecisionError); ok {
				writeError(w, de.Status, de.Message)
				return
			}
			writeError(w, 500, err.Error())
			return
		}
		writeJSON(w, 200, a.projectSnapshot())
	}
}

func (a *App) handleCreateProposal(w http.ResponseWriter, r *http.Request) {
	var in NewProposal
	if err := decodeBody(r, &in); err != nil {
		writeError(w, 400, err.Error())
		return
	}
	a.mu.Lock()
	defer a.mu.Unlock()
	var created string
	err := a.mutate("create proposal", func(p *Project) error {
		prop, err := applyCreateProposal(p, &in)
		if err != nil {
			return err
		}
		created = prop.ID
		return nil
	})
	if err != nil {
		writeEditError(w, err)
		return
	}
	snap := a.projectSnapshot()
	snap["created"] = created
	writeJSON(w, 200, snap)
}

func (a *App) handleCreateComment(w http.ResponseWriter, r *http.Request) {
	var in NewComment
	if err := decodeBody(r, &in); err != nil {
		writeError(w, 400, err.Error())
		return
	}
	a.mu.Lock()
	defer a.mu.Unlock()
	var created string
	err := a.mutate("create comment", func(p *Project) error {
		c, err := applyCreateComment(p, &in)
		if err != nil {
			return err
		}
		created = c.ID
		return nil
	})
	if err != nil {
		writeEditError(w, err)
		return
	}
	snap := a.projectSnapshot()
	snap["created"] = created
	writeJSON(w, 200, snap)
}

func (a *App) handleUpdateComment(w http.ResponseWriter, r *http.Request) {
	id := r.PathValue("id")
	var in NewComment
	if err := decodeBody(r, &in); err != nil {
		writeError(w, 400, err.Error())
		return
	}
	a.mu.Lock()
	defer a.mu.Unlock()
	if _, ok := a.project.findComment(id); !ok {
		writeError(w, 404, fmt.Sprintf("unknown comment at comments.%s", id))
		return
	}
	err := a.mutate("update comment "+id, func(p *Project) error {
		c, ok := p.findComment(id)
		if !ok {
			return &EditError{Status: 404, Message: fmt.Sprintf("unknown comment at comments.%s", id)}
		}
		candidate := Comment{ID: id, Text: in.Text, Start: in.Start, End: in.End}
		if err := ValidateCommentAgainstProject(p, &candidate); err != nil {
			return &EditError{Status: 400, Message: err.Error()}
		}
		c.Text, c.Start, c.End = in.Text, in.Start, in.End
		return nil
	})
	if err != nil {
		writeEditError(w, err)
		return
	}
	writeJSON(w, 200, a.projectSnapshot())
}

func (a *App) handleDeleteComment(w http.ResponseWriter, r *http.Request) {
	id := r.PathValue("id")
	a.mu.Lock()
	defer a.mu.Unlock()
	if _, ok := a.project.findComment(id); !ok {
		writeError(w, 404, fmt.Sprintf("unknown comment at comments.%s", id))
		return
	}
	err := a.mutate("delete comment "+id, func(p *Project) error {
		if !p.removeComment(id) {
			return &EditError{Status: 404, Message: fmt.Sprintf("unknown comment at comments.%s", id)}
		}
		return nil
	})
	if err != nil {
		writeEditError(w, err)
		return
	}
	writeJSON(w, 200, a.projectSnapshot())
}

func (a *App) handleUndo(w http.ResponseWriter, r *http.Request) {
	a.mu.Lock()
	defer a.mu.Unlock()
	done, err := a.history.Undo(&a.project)
	if err != nil {
		writeError(w, 500, err.Error())
		return
	}
	if !done {
		writeError(w, 409, "nothing to undo")
		return
	}
	a.rev++
	a.save()
	snap := a.projectSnapshot()
	snap["undo"] = true
	writeJSON(w, 200, snap)
}

func (a *App) handleRedo(w http.ResponseWriter, r *http.Request) {
	a.mu.Lock()
	defer a.mu.Unlock()
	done, err := a.history.Redo(&a.project)
	if err != nil {
		writeError(w, 500, err.Error())
		return
	}
	if !done {
		writeError(w, 409, "nothing to redo")
		return
	}
	a.rev++
	a.save()
	snap := a.projectSnapshot()
	snap["redo"] = true
	writeJSON(w, 200, snap)
}

func writeEditError(w http.ResponseWriter, err error) {
	switch e := err.(type) {
	case *EditError:
		writeError(w, e.Status, e.Message)
	case *DecisionError:
		writeError(w, e.Status, e.Message)
	case *ProjectError:
		writeError(w, 400, e.Message)
	default:
		writeError(w, 500, err.Error())
	}
}

func main() {
	stdio := flag.Bool("stdio", false, "serve line-delimited JSON requests on stdin (test transport)")
	flag.Parse()
	if *stdio {
		serveStdio(os.Stdin, os.Stdout, newApp())
		return
	}
	addr := os.Getenv("APP_ADDR")
	if addr == "" {
		addr = "127.0.0.1:0"
	}
	l, err := net.Listen("tcp", addr)
	if err != nil {
		log.Fatal(err)
	}
	fmt.Println("APP_URL=http://" + l.Addr().String())
	log.Fatal(http.Serve(l, newApp()))
}

// serveStdio runs the same HTTP handler over a line-delimited JSON protocol.
// It exists so integration tests can exercise the real service in sandboxes
// that forbid binding a local TCP port. Each input line is
// {"method":...,"path":...,"body":<raw JSON>} and each output line is
// {"status":...,"body":<response JSON>}.
func serveStdio(in *os.File, out *os.File, app *App) {
	scanner := bufio.NewScanner(in)
	scanner.Buffer(make([]byte, 0, 64*1024), 16*1024*1024)
	writer := bufio.NewWriter(out)
	type stdioRequest struct {
		Method string          `json:"method"`
		Path   string          `json:"path"`
		Body   json.RawMessage `json:"body"`
	}
	for scanner.Scan() {
		line := strings.TrimSpace(scanner.Text())
		if line == "" {
			continue
		}
		var req stdioRequest
		if err := json.Unmarshal([]byte(line), &req); err != nil {
			fmt.Fprintf(writer, `{"status":400,"body":{"error":"invalid request line: %s"}}`+"\n", err.Error())
			writer.Flush()
			continue
		}
		if req.Method == "" {
			req.Method = "GET"
		}
		httpReq := httptest.NewRequest(req.Method, req.Path, strings.NewReader(string(req.Body)))
		if len(req.Body) > 0 {
			httpReq.Header.Set("content-type", "application/json")
		}
		recorder := httptest.NewRecorder()
		app.ServeHTTP(recorder, httpReq)
		body := recorder.Body.Bytes()
		var embedded json.RawMessage = nil
		if len(body) > 0 && json.Valid(body) {
			embedded = json.RawMessage(body)
		}
		// Static pages do not parse as JSON; return them verbatim so a test
		// can inspect the real HTML/JS served by the app.
		var rawText string
		if embedded == nil {
			rawText = string(body)
		}
		response, err := json.Marshal(struct {
			Status  int             `json:"status"`
			Body    json.RawMessage `json:"body"`
			RawText string          `json:"raw,omitempty"`
		}{
			Status:  recorder.Code,
			Body:    embedded,
			RawText: rawText,
		})
		if err != nil {
			response = []byte(`{"status":500,"body":{"error":"encode failure"}}`)
		}
		writer.Write(response)
		writer.WriteByte('\n')
		writer.Flush()
	}
}
