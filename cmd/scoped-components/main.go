package main

import (
	"context"
	"flag"
	"fmt"
	"log"
	"net/http"
	"os"
	"os/signal"
	"syscall"
	"time"

	"github.com/jfyne/live"
	"github.com/jfyne/live/page"
)

func main() {
	addr := flag.String("addr", defaultAddr(), "HTTP listen address")
	selfTest := flag.Bool("self-test", false, "run the automated HTTP/WebSocket dual-preview self-test and exit")
	flag.Parse()

	if *selfTest {
		ctx, cancel := context.WithTimeout(context.Background(), 60*time.Second)
		defer cancel()
		if err := runSelfTest(ctx); err != nil {
			fmt.Fprintln(os.Stderr, "SELF_TEST_FAIL:", err)
			os.Exit(1)
		}
		fmt.Println("SELF_TEST_OK: dual-preview scoped components driven over HTTP/WebSocket")
		return
	}

	if err := serve(*addr); err != nil {
		log.Fatal(err)
	}
}

func defaultAddr() string {
	if a := os.Getenv("ADDR"); a != "" {
		return a
	}
	if p := os.Getenv("PORT"); p != "" {
		return ":" + p
	}
	return ":8080"
}

// serve starts the demo server and blocks until an interrupt signal.
func serve(addr string) error {
	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
	defer stop()

	router := page.NewScopedRouter()
	handler := NewDemoHandler(router, &DemoStats{Cleanups: map[string]int64{}})
	engine := live.NewHttpHandler(ctx, handler)

	mux := http.NewServeMux()
	mux.Handle("/live.js", live.Javascript{})
	mux.Handle("/live.js.map", live.JavascriptMap{})
	mux.Handle("/", engine)

	srv := &http.Server{
		Addr:              addr,
		Handler:           mux,
		ReadHeaderTimeout: 10 * time.Second,
	}

	errCh := make(chan error, 1)
	go func() {
		log.Printf("scoped-components demo listening on http://localhost%s", addr)
		if err := srv.ListenAndServe(); err != nil && err != http.ErrServerClosed {
			errCh <- err
		}
	}()

	select {
	case err := <-errCh:
		return err
	case <-ctx.Done():
		shutdownCtx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
		defer cancel()
		return srv.Shutdown(shutdownCtx)
	}
}
