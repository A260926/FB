// Package server exposes the radio drill engine over a local HTTP API and
// pushes state updates to the browser pages with server-sent events.
package server

import (
	"bytes"
	"embed"
	"encoding/json"
	"fmt"
	"io/fs"
	"net/http"
	"strconv"
	"sync"
	"time"

	"radiodrill/internal/radio"
)

//go:embed all:web
var webFS embed.FS

// StationConfig names a student seat.
type StationConfig struct {
	ID   int    `json:"id"`
	Name string `json:"name"`
}

// Config configures the drill server.
type Config struct {
	Stations []StationConfig
	TailMs   int64
}

type actionReq struct {
	Session int64 `json:"session"`
}

// StateMsg wraps an engine snapshot with clock/presentation fields that live
// outside the engine.
type StateMsg struct {
	radio.Snapshot
	Speed float64 `json:"speed"`
}

// Server holds the engine, simulated clock and SSE subscribers.
type Server struct {
	engine *radio.Engine
	clock  *radio.Clock

	mu      sync.RWMutex
	subs    map[chan StateMsg]struct{}
	lastSig []byte // signature of the last broadcast, used to suppress no-op ticks
}

// New builds the server and registers the student seats.
func New(cfg Config) *Server {
	clock := radio.NewClock()
	engine := radio.NewEngine(clock, cfg.TailMs)
	for _, st := range cfg.Stations {
		engine.AddStation(st.ID, st.Name)
	}
	s := &Server{engine: engine, clock: clock, subs: map[chan StateMsg]struct{}{}}
	return s
}

// Engine is exposed for the scenario CLI and tests.
func (s *Server) Engine() *radio.Engine { return s.engine }

func (s *Server) state() StateMsg {
	return StateMsg{Snapshot: s.engine.Snapshot(), Speed: s.clock.Speed()}
}

// broadcast sends the current state to every SSE subscribers. Slow clients are
// dropped; EventSource reconnects and immediately receives a fresh snapshot.
// No-op broadcasts (identical state) are skipped.
func (s *Server) broadcast() {
	msg := s.state()
	sig, _ := json.Marshal(msg)
	s.mu.Lock()
	if bytes.Equal(sig, s.lastSig) {
		s.mu.Unlock()
		return
	}
	s.lastSig = sig
	subs := make([]chan StateMsg, 0, len(s.subs))
	for ch := range s.subs {
		subs = append(subs, ch)
	}
	s.mu.Unlock()
	for _, ch := range subs {
		select {
		case ch <- msg:
		default:
		}
	}
}

// StartTicker periodically re-broadcasts so tail-window expiry and clock
// movement reach the pages even when no button event occurs. The tick runs on
// wall time; the simulated clock decides what state is read.
func (s *Server) StartTicker(interval time.Duration) {
	go func() {
		ticker := time.NewTicker(interval)
		defer ticker.Stop()
		for range ticker.C {
			s.broadcast()
		}
	}()
}

func (s *Server) subscribe() chan StateMsg {
	ch := make(chan StateMsg, 8)
	s.mu.Lock()
	s.subs[ch] = struct{}{}
	s.mu.Unlock()
	return ch
}

func (s *Server) unsubscribe(ch chan StateMsg) {
	s.mu.Lock()
	delete(s.subs, ch)
	s.mu.Unlock()
	close(ch)
}

// Handler wires every route onto a stdlib mux.
func (s *Server) Handler() http.Handler {
	mux := http.NewServeMux()

	static, _ := fs.Sub(webFS, "web/static")
	mux.Handle("GET /static/", http.StripPrefix("/static/", http.FileServer(http.FS(static))))
	mux.HandleFunc("GET /", func(w http.ResponseWriter, r *http.Request) {
		if r.URL.Path != "/" {
			http.NotFound(w, r)
			return
		}
		s.servePage(w, "index.html")
	})
	mux.HandleFunc("GET /station/", s.stationPage)
	mux.HandleFunc("GET /instructor/", func(w http.ResponseWriter, r *http.Request) {
		s.servePage(w, "instructor.html")
	})

	mux.HandleFunc("GET /api/state", func(w http.ResponseWriter, r *http.Request) {
		writeJSON(w, s.state())
	})
	mux.HandleFunc("GET /api/events", s.sse)
	mux.HandleFunc("POST /api/reset", func(w http.ResponseWriter, r *http.Request) {
		s.engine.Reset()
		s.broadcast()
		writeJSON(w, map[string]string{"status": "reset"})
	})
	mux.HandleFunc("POST /api/batch", s.batch)
	mux.HandleFunc("POST /api/clock/speed", s.setSpeed)

	mux.HandleFunc("POST /api/stations/{id}/connect", s.connect)
	mux.HandleFunc("POST /api/stations/{id}/disconnect", s.disconnect)
	mux.HandleFunc("POST /api/stations/{id}/press", s.act(radio.ReqPress))
	mux.HandleFunc("POST /api/stations/{id}/release", s.act(radio.ReqRelease))
	mux.HandleFunc("POST /api/stations/{id}/emergency", s.act(radio.ReqEmergency))
	return mux
}

func (s *Server) servePage(w http.ResponseWriter, name string) {
	data, err := webFS.ReadFile("web/" + name)
	if err != nil {
		http.Error(w, "page missing", http.StatusInternalServerError)
		return
	}
	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	_, _ = w.Write(data)
}

func (s *Server) stationPage(w http.ResponseWriter, r *http.Request) {
	// /station/ and /station/{id}/ both render the same single-seat console;
	// the id is read from the path in JavaScript.
	s.servePage(w, "station.html")
}

func (s *Server) sse(w http.ResponseWriter, r *http.Request) {
	flusher, ok := w.(http.Flusher)
	if !ok {
		http.Error(w, "streaming unsupported", http.StatusInternalServerError)
		return
	}
	w.Header().Set("Content-Type", "text/event-stream")
	w.Header().Set("Cache-Control", "no-store")
	w.Header().Set("Connection", "keep-alive")
	ch := s.subscribe()
	defer s.unsubscribe(ch)
	// Initial snapshot so a reconnecting client resynchronizes immediately.
	writeSSE(w, s.state())
	flusher.Flush()
	for {
		select {
		case <-r.Context().Done():
			return
		case msg := <-ch:
			writeSSE(w, msg)
			flusher.Flush()
		}
	}
}

func writeSSE(w http.ResponseWriter, msg StateMsg) {
	data, _ := json.Marshal(msg)
	fmt.Fprintf(w, "data: %s\n\n", data)
}

// batch applies several requests at one logical instant. The engine stamps
// them with the same clock value and arbitrates collisions by seat id, which
// the scripted scenarios use to make same-instant contention deterministic.
func (s *Server) batch(w http.ResponseWriter, r *http.Request) {
	var body struct {
		Requests []struct {
			Kind    string `json:"kind"`
			Station int    `json:"station"`
			Session int64  `json:"session"`
		} `json:"requests"`
	}
	if !decode(w, r, &body) {
		return
	}
	now := s.engine.Snapshot().Now
	reqs := make([]radio.Request, len(body.Requests))
	for i, item := range body.Requests {
		reqs[i] = radio.Request{At: now, Kind: item.Kind,
			Station: item.Station, Session: item.Session}
	}
	outs := s.engine.ApplyBatch(reqs)
	s.broadcast()
	writeJSON(w, map[string]any{"outcomes": outs})
}

func (s *Server) setSpeed(w http.ResponseWriter, r *http.Request) {
	var body struct {
		Speed float64 `json:"speed"`
	}
	if !decode(w, r, &body) {
		return
	}
	s.clock.SetSpeed(body.Speed)
	s.broadcast()
	writeJSON(w, map[string]float64{"speed": s.clock.Speed()})
}

// connect returns the seat's current session when already online, otherwise
// performs a reconnect (which invalidates every pre-disconnect event).
func (s *Server) connect(w http.ResponseWriter, r *http.Request) {
	id, ok := seatID(w, r)
	if !ok {
		return
	}
	snap := s.engine.Snapshot()
	for _, st := range snap.Stations {
		if st.ID == id {
			if st.Connected {
				writeJSON(w, map[string]any{"session": st.Session, "connected": true})
				return
			}
			out := s.engine.Apply(radio.Request{At: snap.Now, Kind: radio.ReqReconnect, Station: id})
			s.broadcast()
			writeJSON(w, map[string]any{"session": out.Session, "connected": true, "outcome": out})
			return
		}
	}
	http.Error(w, "未知席位", http.StatusNotFound)
}

func (s *Server) disconnect(w http.ResponseWriter, r *http.Request) {
	id, ok := seatID(w, r)
	if !ok {
		return
	}
	now := s.engine.Snapshot().Now
	out := s.engine.Apply(radio.Request{At: now, Kind: radio.ReqDisconnect, Station: id})
	s.broadcast()
	writeJSON(w, out)
}

// act builds a button-action handler. The browser supplies its session token
// so events from a dead connection are rejected as stale.
func (s *Server) act(kind string) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		id, ok := seatID(w, r)
		if !ok {
			return
		}
		var body actionReq
		if !decode(w, r, &body) {
			return
		}
		now := s.engine.Snapshot().Now
		out := s.engine.Apply(radio.Request{
			At: now, Kind: kind, Station: id, Session: body.Session,
		})
		s.broadcast()
		writeJSON(w, out)
	}
}

func seatID(w http.ResponseWriter, r *http.Request) (int, bool) {
	id, err := strconv.Atoi(r.PathValue("id"))
	if err != nil || id <= 0 {
		http.Error(w, "席位编号无效", http.StatusBadRequest)
		return 0, false
	}
	return id, true
}

func decode(w http.ResponseWriter, r *http.Request, v any) bool {
	dec := json.NewDecoder(r.Body)
	if err := dec.Decode(v); err != nil {
		http.Error(w, "请求体不是有效 JSON", http.StatusBadRequest)
		return false
	}
	return true
}

func writeJSON(w http.ResponseWriter, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	_ = json.NewEncoder(w).Encode(v)
}
