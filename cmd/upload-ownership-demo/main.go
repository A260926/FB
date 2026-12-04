// Command upload-ownership-demo walks through the full upload ownership
// lifecycle on top of httptest:
//
//  1. a synchronous in-request check through Context.BorrowUploads,
//  2. Detach handing an independent, owned file set over to background work,
//  3. two Retain holders releasing independently while sharing one copy,
//  4. reclamation of the private temp directory only after the last reader
//     closes.
//
// Every stage asserts the exact bytes and the temp directory's lifetime. The
// process exits non-zero on the first failed assertion.
package main

import (
	"bytes"
	"context"
	"errors"
	"fmt"
	"io"
	"mime/multipart"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"

	"github.com/gin-gonic/gin"
)

type stage struct {
	name string
}

func (s stage) failf(format string, args ...any) {
	fmt.Fprintf(os.Stderr, "FAIL [%s]: %s\n", s.name, fmt.Sprintf(format, args...))
	os.Exit(1)
}

func (s stage) check(err error) {
	if err != nil {
		s.failf("unexpected error: %v", err)
	}
}

func expect(err error, target error, s stage, what string) {
	if !errors.Is(err, target) {
		s.failf("%s: expected error wrapping %v, got %v", what, target, err)
	}
}

func readAll(s stage, r io.Reader) []byte {
	data, err := io.ReadAll(r)
	s.check(err)
	return data
}

func assertBytes(s stage, got, want []byte, what string) {
	if !bytes.Equal(got, want) {
		s.failf("%s: expected %q, got %q", what, want, got)
	}
	fmt.Printf("  ok: %s (%d bytes)\n", what, len(want))
}

func dirExists(s stage, dir string) bool {
	_, err := os.Stat(dir)
	if err == nil {
		return true
	}
	if errors.Is(err, os.ErrNotExist) {
		return false
	}
	s.check(err)
	return false
}

func main() {
	gin.SetMode(gin.ReleaseMode)

	tempRoot, err := os.MkdirTemp("", "upload-ownership-demo-")
	if err != nil {
		fmt.Fprintf(os.Stderr, "FAIL: cannot create temp root: %v\n", err)
		os.Exit(1)
	}
	defer os.RemoveAll(tempRoot)

	first := []byte("first-file-payload")
	second := []byte("second-file-payload-longer")

	router := gin.New()
	var (
		view        *gin.UploadView
		h1, h2      *gin.UploadHandle
		detachedDir string
	)
	router.POST("/upload", func(c *gin.Context) {
		s := stage{name: "in-request check"}

		// Stage 1: synchronous check inside the request. The view copies
		// nothing and every reader has an independent position.
		var err error
		view, err = c.BorrowUploads("file")
		s.check(err)
		if view.Len() != 2 {
			s.failf("expected 2 borrowed files, got %d", view.Len())
		}
		for i, want := range [][]byte{first, second} {
			r, err := view.Open(i)
			s.check(err)
			assertBytes(s, readAll(s, r), want, fmt.Sprintf("borrowed file %d", i))
			s.check(r.Close())
		}
		meta, err := view.File(1)
		s.check(err)
		if meta.Filename != "second.txt" {
			s.failf("unexpected parsed filename %q", meta.Filename)
		}
		fmt.Println("stage 1: in-request borrow reads exact bytes without copying")

		// Stage 2: hand an independent set over. The 1 MiB budget is measured
		// against bytes actually read, not FileHeader.Size.
		set, err := view.Detach(context.Background(), tempRoot, 1<<20)
		s.check(err)
		detachedDir = set.Dir()
		if !dirExists(s, detachedDir) {
			s.failf("detached directory %s was not created", detachedDir)
		}
		if filepath.Dir(detachedDir) != tempRoot {
			s.failf("detached dir %s is not inside the app-provided root %s", detachedDir, tempRoot)
		}
		entries, err := os.ReadDir(detachedDir)
		s.check(err)
		for _, e := range entries {
			if e.Name() == "first.txt" || e.Name() == "second.txt" {
				s.failf("client filename %q leaked onto the filesystem", e.Name())
			}
		}
		fmt.Printf("stage 2: detached into private random dir %s\n", detachedDir)

		// Validation contract of Detach.
		_, err = view.Detach(nil, tempRoot, 1)
		if err == nil {
			s.failf("nil context must be rejected")
		}
		_, err = view.Detach(context.Background(), tempRoot, -1)
		if err == nil {
			s.failf("negative budget must be rejected")
		}
		fmt.Println("  ok: nil context and negative budget are rejected")

		// Stage 3: two independent holders sharing the same read-only files.
		h1, err = set.Retain()
		s.check(err)
		h2, err = h1.Retain()
		s.check(err)
	})

	body := &bytes.Buffer{}
	mw := multipart.NewWriter(body)
	for _, p := range []struct {
		name string
		data []byte
	}{
		{name: "first.txt", data: first},
		{name: "second.txt", data: second},
	} {
		w, err := mw.CreateFormFile("file", p.name)
		if err != nil {
			fmt.Fprintf(os.Stderr, "FAIL: %v\n", err)
			os.Exit(1)
		}
		if _, err := w.Write(p.data); err != nil {
			fmt.Fprintf(os.Stderr, "FAIL: %v\n", err)
			os.Exit(1)
		}
	}
	if err := mw.Close(); err != nil {
		fmt.Fprintf(os.Stderr, "FAIL: %v\n", err)
		os.Exit(1)
	}
	req := httptest.NewRequest(http.MethodPost, "/upload", body)
	req.Header.Set("Content-Type", mw.FormDataContentType())
	router.ServeHTTP(httptest.NewRecorder(), req)

	s := stage{name: "post-request ownership"}

	// The request has ended: the borrow is dead and cannot be detached from.
	_, err = view.Open(0)
	expect(err, gin.ErrUploadLifetime, s, "Open on expired view")
	_, err = view.Detach(context.Background(), tempRoot, 1<<20)
	expect(err, gin.ErrUploadLifetime, s, "Detach on expired view")
	fmt.Println("stage 1b: expired borrow reports the lifecycle error")

	// Stage 2b: the detached set reads correctly with the request gone and the
	// original multipart temp files already cleaned up by net/http.
	r1, err := h1.Open(0)
	s.check(err)
	assertBytes(s, readAll(s, r1), first, "detached file 0 through holder 1")
	s.check(r1.Close())
	r2Check, err := h2.Open(1)
	s.check(err)
	assertBytes(s, readAll(s, r2Check), second, "detached file 1 through holder 2")
	s.check(r2Check.Close())

	// r2 and r3 stay unread until after the holders close, proving readers
	// opened before release keep both the data and the directory alive.
	r2, err := h2.Open(1)
	s.check(err)
	r3, err := h2.Open(0)
	s.check(err)

	// Stage 3b: release holder 1; holder 2 and all open readers are unaffected.
	s.check(h1.Close())
	s.check(h1.Close()) // Close is idempotent.
	_, err = h1.Open(0)
	expect(err, gin.ErrUploadLifetime, s, "Open on closed holder")
	_, err = h1.Retain()
	expect(err, gin.ErrUploadLifetime, s, "Retain on closed holder")
	if !dirExists(s, detachedDir) {
		s.failf("directory vanished while holder 2 and readers are alive")
	}
	fmt.Println("stage 3: holder 1 released; holder 2 and readers keep the files alive")

	// Holder 2 releases: no new reads, but r2 and r3 still pin the directory.
	s.check(h2.Close())
	_, err = h2.Open(0)
	expect(err, gin.ErrUploadLifetime, s, "Open after last holder closed")
	assertBytes(s, readAll(s, r2), second, "reader opened before close still finishes")
	if !dirExists(s, detachedDir) {
		s.failf("directory vanished while readers are still open")
	}
	s.check(r2.Close())
	if !dirExists(s, detachedDir) {
		s.failf("directory vanished while the last reader is open")
	}
	fmt.Println("stage 4a: directory survives until every open reader closes")

	// Last reader closes: the private directory is reclaimed.
	assertBytes(s, readAll(s, r3), first, "last reader reads to the end")
	s.check(r3.Close())
	if dirExists(s, detachedDir) {
		s.failf("directory %s still exists after the last reader closed", detachedDir)
	}
	fmt.Println("stage 4b: last reader close reclaimed the private directory")

	fmt.Println("\nUPLOAD OWNERSHIP DEMO OK")
}
