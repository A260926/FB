package libwebsocketd

import (
	"io"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"runtime"
	"strings"
	"testing"
	"time"

	"github.com/gorilla/websocket"
)

// Only existing raw relay and maxforks behavior; no new protocol implementation.
func TestBaselineWebsocketAndCGI(t *testing.T) {
	if runtime.GOOS == "windows" {
		t.Skip("baseline uses POSIX cat and CGI shell")
	}
	dir := t.TempDir()
	if err := os.WriteFile(filepath.Join(dir, "probe"), []byte("#!/bin/sh\nprintf 'Content-Type: text/plain\\r\\n\\r\\ncgi-ok'\n"), 0700); err != nil {
		t.Fatal(err)
	}
	log := RootLogScope(LogFatal, func(*LogScope, LogLevel, string, string, string, ...interface{}) {})
	h := NewWebsocketdServer(&Config{CommandName: "/bin/cat", CgiDir: dir, AnyOrigin: true, HandshakeTimeout: time.Second, MaxFrameSize: 1 << 20}, log, 1)
	returned := make(chan struct{}, 1)
	s := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		h.ServeHTTP(w, r)
		if r.URL.Path == "/ws" {
			returned <- struct{}{}
		}
	}))
	defer s.Close()
	ws, _, err := websocket.DefaultDialer.Dial("ws"+strings.TrimPrefix(s.URL, "http")+"/ws", nil)
	if err != nil {
		t.Fatal(err)
	}
	defer ws.Close()
	_ = ws.SetReadDeadline(time.Now().Add(5 * time.Second))
	if err := ws.WriteMessage(websocket.TextMessage, []byte("alpha")); err != nil {
		t.Fatal(err)
	}
	kind, data, err := ws.ReadMessage()
	if err != nil || kind != websocket.TextMessage || string(data) != "alpha" {
		t.Fatalf("raw relay: type=%d data=%q err=%v", kind, data, err)
	}
	client := &http.Client{Timeout: 5 * time.Second}
	busy, err := client.Get(s.URL + "/probe")
	if err != nil {
		t.Fatal(err)
	}
	_ = busy.Body.Close()
	if busy.StatusCode != http.StatusTooManyRequests {
		t.Fatalf("shared fork limit: %d", busy.StatusCode)
	}
	_ = ws.Close()
	select {
	case <-returned:
	case <-time.After(5 * time.Second):
		t.Fatal("raw session cleanup did not finish")
	}
	ok, err := client.Get(s.URL + "/probe")
	if err != nil {
		t.Fatal(err)
	}
	body, err := io.ReadAll(ok.Body)
	_ = ok.Body.Close()
	if err != nil || ok.StatusCode != 200 || string(body) != "cgi-ok" {
		t.Fatalf("CGI after cleanup: status=%d body=%q err=%v", ok.StatusCode, body, err)
	}
	t.Log("raw WebSocket echo=alpha; concurrent CGI=429; after session reap CGI=200 cgi-ok")
}
