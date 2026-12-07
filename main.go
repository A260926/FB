package main

import (
	"bytes"
	"embed"
	"encoding/json"
	"errors"
	"fmt"
	"io/fs"
	"log"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"sync"
)

//go:embed web/* fixtures/project.json
var assets embed.FS

type store struct {
	mu      sync.RWMutex
	project Project
}

var appStore *store

func dataFile() string {
	if p := os.Getenv("APP_DATA_FILE"); p != "" {
		return p
	}
	return filepath.Join("data", "project.json")
}

func loadInitialProject() Project {
	if b, err := os.ReadFile(dataFile()); err == nil {
		var p Project
		dec := json.NewDecoder(bytes.NewReader(b))
		if err := dec.Decode(&p); err == nil && validateProject(&p) == nil {
			return p
		}
		log.Printf("ignoring unreadable saved project at %s, using embedded fixture", dataFile())
	}
	b, err := assets.ReadFile("fixtures/project.json")
	if err != nil {
		panic(err)
	}
	var p Project
	if err := json.Unmarshal(b, &p); err != nil {
		panic(err)
	}
	return p
}

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json")
	w.WriteHeader(status)
	enc := json.NewEncoder(w)
	_ = enc.Encode(v)
}

func writeError(w http.ResponseWriter, err error) {
	var ge *gateError
	status := http.StatusUnprocessableEntity
	resp := map[string]any{"error": err.Error()}
	if errors.As(err, &ge) && ge.id != "" {
		resp["gateId"] = ge.id
	}
	writeJSON(w, status, resp)
}

// strictDecoder 拒绝未知字段，避免未知参数被静默忽略。
func strictDecoder(r *http.Request) *json.Decoder {
	dec := json.NewDecoder(r.Body)
	dec.DisallowUnknownFields()
	return dec
}

func newApp() http.Handler {
	if appStore == nil {
		appStore = &store{project: loadInitialProject()}
	}
	m := http.NewServeMux()

	m.HandleFunc("GET /api/project", func(w http.ResponseWriter, r *http.Request) {
		appStore.mu.RLock()
		p := appStore.project
		appStore.mu.RUnlock()
		writeJSON(w, http.StatusOK, p)
	})

	m.HandleFunc("POST /api/project", func(w http.ResponseWriter, r *http.Request) {
		var p Project
		if err := strictDecoder(r).Decode(&p); err != nil {
			writeError(w, projErr("invalid project JSON: %v", err))
			return
		}
		if err := validateProject(&p); err != nil {
			writeError(w, err) // 422，已保存项目保持不变
			return
		}
		appStore.mu.Lock()
		appStore.project = p
		appStore.mu.Unlock()
		if err := persistProject(&p); err != nil {
			log.Printf("warning: project validated but not persisted: %v", err)
		}
		writeJSON(w, http.StatusOK, p)
	})

	m.HandleFunc("GET /api/export", func(w http.ResponseWriter, r *http.Request) {
		appStore.mu.RLock()
		p := appStore.project
		appStore.mu.RUnlock()
		w.Header().Set("Content-Disposition", `attachment; filename="project.json"`)
		writeJSON(w, http.StatusOK, p)
	})

	m.HandleFunc("POST /api/run", func(w http.ResponseWriter, r *http.Request) {
		var req runRequest
		if err := strictDecoder(r).Decode(&req); err != nil {
			writeError(w, projErr("invalid run request: %v", err))
			return
		}
		result, err := runProject(&req.Project)
		if err != nil {
			writeError(w, err)
			return
		}
		writeJSON(w, http.StatusOK, result)
	})

	web, err := fs.Sub(assets, "web")
	if err != nil {
		panic(err)
	}
	m.Handle("/", http.FileServer(http.FS(web)))
	return m
}

func persistProject(p *Project) error {
	b, err := json.MarshalIndent(p, "", "  ")
	if err != nil {
		return err
	}
	path := dataFile()
	if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
		return err
	}
	tmp := path + ".tmp"
	if err := os.WriteFile(tmp, b, 0o644); err != nil {
		return err
	}
	return os.Rename(tmp, path)
}

func main() {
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
