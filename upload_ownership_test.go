// Copyright 2024 The Gin Authors. All rights reserved.
// Use of this source code is governed by a MIT style
// license that can be found in the LICENSE file.

package gin

import (
	"bytes"
	"context"
	"errors"
	"io"
	"mime/multipart"
	"net/http"
	"net/http/httptest"
	"os"
	"sync"
	"testing"
	"time"

	"github.com/stretchr/testify/assert"
	"github.com/stretchr/testify/require"
)

// uploadPart is one file part used to build multipart request bodies.
type uploadPart struct {
	field    string
	filename string
	content  []byte
}

// buildUploadRequest builds a multipart/form-data request carrying the given
// file parts plus a plain text field.
func buildUploadRequest(t *testing.T, parts ...uploadPart) *http.Request {
	t.Helper()
	buf := new(bytes.Buffer)
	mw := multipart.NewWriter(buf)
	require.NoError(t, mw.WriteField("note", "synchronous-check"))
	for _, p := range parts {
		w, err := mw.CreateFormFile(p.field, p.filename)
		require.NoError(t, err)
		_, err = w.Write(p.content)
		require.NoError(t, err)
	}
	require.NoError(t, mw.Close())
	req := httptest.NewRequest(http.MethodPost, "/upload", buf)
	req.Header.Set("Content-Type", mw.FormDataContentType())
	return req
}

func newUploadRouter(t *testing.T, maxMemory int64) *Engine {
	t.Helper()
	router := New()
	if maxMemory > 0 {
		router.MaxMultipartMemory = maxMemory
	}
	return router
}

func readAll(t *testing.T, r io.Reader) []byte {
	t.Helper()
	data, err := io.ReadAll(r)
	require.NoError(t, err)
	return data
}

// waitForViewClosed blocks until the borrow session's invalidation has actually
// closed the view, removing the scheduling race between context.AfterFunc and
// the handler's post-cancellation calls.
func waitForViewClosed(t *testing.T, v *UploadView) {
	t.Helper()
	deadline := time.Now().Add(5 * time.Second)
	for time.Now().Before(deadline) {
		v.mu.Lock()
		closed := v.closed
		v.mu.Unlock()
		if closed {
			return
		}
		time.Sleep(time.Millisecond)
	}
	t.Fatal("borrowed view was not invalidated after request cancellation")
}

// TestBorrowUploadsPreservesOrderAndNames checks field filtering, ordering and
// parsed filenames without copying any file.
func TestBorrowUploadsPreservesOrderAndNames(t *testing.T) {
	router := newUploadRouter(t, 0)
	parts := []uploadPart{
		{field: "file", filename: "a.txt", content: []byte("aaa")},
		{field: "other", filename: "skip.bin", content: []byte("nope")},
		{field: "file", filename: "b.txt", content: []byte("bbbb")},
		{field: "file", filename: "c.txt", content: []byte("ccccc")},
	}
	var view *UploadView
	router.POST("/upload", func(c *Context) {
		var err error
		view, err = c.BorrowUploads("file")
		require.NoError(t, err)
		c.Status(http.StatusOK)
	})

	w := httptest.NewRecorder()
	router.ServeHTTP(w, buildUploadRequest(t, parts...))
	require.Equal(t, http.StatusOK, w.Code)

	require.Equal(t, 3, view.Len())
	for i, want := range parts {
		if i == 1 {
			continue
		}
		idx := i
		if i > 1 {
			idx = i - 1
		}
		meta, err := view.File(idx)
		require.NoError(t, err)
		assert.Equal(t, "file", meta.Field)
		assert.Equal(t, idx, meta.Index)
		assert.Equal(t, want.filename, meta.Filename)
	}

	_, err := view.File(3)
	assert.Error(t, err)
	_, err = view.Open(3)
	assert.Error(t, err)
	_, err = view.Open(-1)
	assert.Error(t, err)
}

// TestBorrowUploadsIndependentReadPositions opens several readers on the same
// file and verifies each one keeps its own position.
func TestBorrowUploadsIndependentReadPositions(t *testing.T) {
	router := newUploadRouter(t, 0)
	content := []byte("0123456789abcdef")
	router.POST("/upload", func(c *Context) {
		v, err := c.BorrowUploads("file")
		require.NoError(t, err)
		r1, err := v.Open(0)
		require.NoError(t, err)
		r2, err := v.Open(0)
		require.NoError(t, err)

		head := make([]byte, 4)
		_, err = io.ReadFull(r1, head)
		require.NoError(t, err)
		assert.Equal(t, content[:4], head)

		// r2 must still start at the beginning.
		assert.Equal(t, content, readAll(t, r2))
		// r1 continues from its own position.
		assert.Equal(t, content[4:], readAll(t, r1))
		require.NoError(t, r1.Close())
		require.NoError(t, r2.Close())
		// Close is idempotent.
		require.NoError(t, r1.Close())
		c.Status(http.StatusOK)
	})
	w := httptest.NewRecorder()
	router.ServeHTTP(w, buildUploadRequest(t, uploadPart{"file", "f.bin", content}))
	require.Equal(t, http.StatusOK, w.Code)
}

// TestBorrowUploadsExpiresOnReturn proves that normal return, Abort return and
// panic unwinding all invalidate the view and its readers.
func TestBorrowUploadsExpiresOnReturn(t *testing.T) {
	t.Run("normal return", func(t *testing.T) {
		router := newUploadRouter(t, 0)
		var view *UploadView
		var reader io.ReadCloser
		router.POST("/upload", func(c *Context) {
			var err error
			view, err = c.BorrowUploads("file")
			require.NoError(t, err)
			reader, err = view.Open(0)
			require.NoError(t, err)
		})
		router.ServeHTTP(httptest.NewRecorder(),
			buildUploadRequest(t, uploadPart{"file", "a.txt", []byte("hello")}))

		_, err := view.Open(0)
		assert.ErrorIs(t, err, ErrUploadLifetime)
		_, err = view.Detach(context.Background(), t.TempDir(), 1024)
		assert.ErrorIs(t, err, ErrUploadLifetime)
		_, err = reader.Read(make([]byte, 1))
		assert.ErrorIs(t, err, ErrUploadLifetime)
		assert.NoError(t, reader.Close())
	})

	t.Run("abort return", func(t *testing.T) {
		router := newUploadRouter(t, 0)
		var view *UploadView
		entered := make(chan struct{})
		release := make(chan struct{})
		router.POST("/upload", func(c *Context) {
			var err error
			view, err = c.BorrowUploads("file")
			require.NoError(t, err)
			close(entered)
			<-release
			c.Abort()
			// Abort alone must not end the borrow: the view still works here.
			r, err := view.Open(0)
			require.NoError(t, err)
			assert.Equal(t, []byte("x"), readAll(t, r))
			require.NoError(t, r.Close())
		}, func(c *Context) {
			t.Fatal("second handler must not run after Abort")
		})
		done := make(chan struct{})
		go func() {
			router.ServeHTTP(httptest.NewRecorder(),
				buildUploadRequest(t, uploadPart{"file", "a.txt", []byte("x")}))
			close(done)
		}()
		<-entered
		// While the request is still in flight the view remains usable.
		select {
		case <-done:
			t.Fatal("handler should block on release channel")
		default:
		}
		close(release)
		<-done

		_, err := view.Open(0)
		assert.ErrorIs(t, err, ErrUploadLifetime)
	})

	t.Run("panic unwind", func(t *testing.T) {
		router := newUploadRouter(t, 0)
		var view *UploadView
		var reader io.ReadCloser
		router.POST("/upload", func(c *Context) {
			var err error
			view, err = c.BorrowUploads("file")
			require.NoError(t, err)
			reader, err = view.Open(0)
			require.NoError(t, err)
			panic("boom")
		})
		func() {
			defer func() {
				assert.NotNil(t, recover())
			}()
			router.ServeHTTP(httptest.NewRecorder(),
				buildUploadRequest(t, uploadPart{"file", "a.txt", []byte("hello")}))
		}()
		_, err := view.Open(0)
		assert.ErrorIs(t, err, ErrUploadLifetime)
		_, err = reader.Read(make([]byte, 1))
		assert.ErrorIs(t, err, ErrUploadLifetime)
	})
}

// TestBorrowUploadsHandleContextReentry ensures re-entrant dispatch does not end
// the outer request's borrow.
func TestBorrowUploadsHandleContextReentry(t *testing.T) {
	router := newUploadRouter(t, 0)
	var outerView *UploadView
	router.POST("/inner", func(c *Context) {
		inner, err := c.BorrowUploads("file")
		require.NoError(t, err)
		r, err := inner.Open(0)
		require.NoError(t, err)
		assert.Equal(t, []byte("inner-data"), readAll(t, r))
		require.NoError(t, r.Close())
		c.Status(http.StatusOK)
	})
	router.POST("/upload", func(c *Context) {
		var err error
		outerView, err = c.BorrowUploads("file")
		require.NoError(t, err)
		c.Request.URL.Path = "/inner"
		router.HandleContext(c)
		// The outer borrow survives the inner dispatch.
		r, err := outerView.Open(0)
		require.NoError(t, err)
		assert.Equal(t, []byte("inner-data"), readAll(t, r))
		require.NoError(t, r.Close())
	})
	router.ServeHTTP(httptest.NewRecorder(),
		buildUploadRequest(t, uploadPart{"file", "a.txt", []byte("inner-data")}))

	_, err := outerView.Open(0)
	assert.ErrorIs(t, err, ErrUploadLifetime)
}

// TestBorrowUploadsRequestCancellation cancels the request context while the
// handler is blocked and checks that the view and its readers die immediately.
func TestBorrowUploadsRequestCancellation(t *testing.T) {
	router := newUploadRouter(t, 0)
	checked := make(chan error, 4)
	ready := make(chan struct{})
	block := make(chan struct{})
	var view *UploadView
	router.POST("/upload", func(c *Context) {
		var err error
		view, err = c.BorrowUploads("file")
		if err != nil {
			checked <- err
			return
		}
		reader, err := view.Open(0)
		if err != nil {
			checked <- err
			return
		}
		close(ready)
		<-block
		_, err = view.Open(0)
		checked <- err
		_, err = view.Detach(context.Background(), t.TempDir(), 1024)
		checked <- err
		_, err = reader.Read(make([]byte, 1))
		checked <- err
	})

	req := buildUploadRequest(t, uploadPart{"file", "a.txt", []byte("hello")})
	ctx, cancel := context.WithCancel(req.Context())
	req = req.WithContext(ctx)
	done := make(chan struct{})
	go func() {
		router.ServeHTTP(httptest.NewRecorder(), req)
		close(done)
	}()
	<-ready
	cancel()
	waitForViewClosed(t, view)
	close(block)
	<-done
	close(checked)

	var errs []error
	for err := range checked {
		errs = append(errs, err)
	}
	require.Len(t, errs, 3)
	for _, err := range errs {
		assert.ErrorIs(t, err, ErrUploadLifetime)
	}
}

// TestBorrowUploadsContextCopy shares the request lifetime with a copied
// Context; neither the copy nor a view taken through it outlives the request.
func TestBorrowUploadsContextCopy(t *testing.T) {
	router := newUploadRouter(t, 0)
	var copyView *UploadView
	var cp *Context
	router.POST("/upload", func(c *Context) {
		cp = c.Copy()
		var err error
		copyView, err = cp.BorrowUploads("file")
		require.NoError(t, err)
		r, err := copyView.Open(0)
		require.NoError(t, err)
		assert.Equal(t, []byte("copied"), readAll(t, r))
		require.NoError(t, r.Close())
	})
	router.ServeHTTP(httptest.NewRecorder(),
		buildUploadRequest(t, uploadPart{"file", "a.txt", []byte("copied")}))

	// The request has ended: the old view is dead and borrowing through the
	// copy cannot resurrect an entry point into the finished request.
	_, err := copyView.Open(0)
	assert.ErrorIs(t, err, ErrUploadLifetime)
	_, err = cp.BorrowUploads("file")
	assert.ErrorIs(t, err, ErrUploadLifetime)
}

// TestBorrowUploadsPooledContextReuse runs two requests over one Engine and
// proves an old view cannot reach the new request's uploads.
func TestBorrowUploadsPooledContextReuse(t *testing.T) {
	router := newUploadRouter(t, 0)
	var oldView *UploadView
	router.POST("/upload", func(c *Context) {
		view, err := c.BorrowUploads("file")
		require.NoError(t, err)
		r, err := view.Open(0)
		require.NoError(t, err)
		data := readAll(t, r)
		require.NoError(t, r.Close())
		switch string(data) {
		case "first":
			oldView = view
		case "second":
			// The new request must not see anything from the previous one.
			assert.Equal(t, 1, view.Len())
			meta, err := view.File(0)
			require.NoError(t, err)
			assert.Equal(t, "second.txt", meta.Filename)
			// The stale view is already unusable.
			_, err = oldView.Open(0)
			assert.ErrorIs(t, err, ErrUploadLifetime)
		default:
			t.Fatalf("unexpected payload %q", data)
		}
	})

	router.ServeHTTP(httptest.NewRecorder(),
		buildUploadRequest(t, uploadPart{"file", "first.txt", []byte("first")}))
	router.ServeHTTP(httptest.NewRecorder(),
		buildUploadRequest(t, uploadPart{"file", "second.txt", []byte("second")}))

	_, err := oldView.Open(0)
	assert.ErrorIs(t, err, ErrUploadLifetime)
}

// TestBorrowUploadsCoexistsWithFormFile verifies the two APIs do not interfere
// and the borrow never takes over a resource opened through FormFile.
func TestBorrowUploadsCoexistsWithFormFile(t *testing.T) {
	router := newUploadRouter(t, 1) // force disk-backed multipart files
	router.POST("/upload", func(c *Context) {
		header, err := c.FormFile("file")
		require.NoError(t, err)
		formFile, err := header.Open()
		require.NoError(t, err)
		defer formFile.Close()

		view, err := c.BorrowUploads("file")
		require.NoError(t, err)
		borrowed, err := view.Open(0)
		require.NoError(t, err)

		// Both readers are independent and fully readable.
		assert.Equal(t, []byte("payload"), readAll(t, formFile))
		assert.Equal(t, []byte("payload"), readAll(t, borrowed))
		require.NoError(t, borrowed.Close())

		// The application-owned reader still works after the borrowed one closes.
		_, err = formFile.Seek(0, io.SeekStart)
		require.NoError(t, err)
		assert.Equal(t, []byte("payload"), readAll(t, formFile))
		c.Status(http.StatusOK)
	})
	w := httptest.NewRecorder()
	router.ServeHTTP(w, buildUploadRequest(t, uploadPart{"file", "a.txt", []byte("payload")}))
	assert.Equal(t, http.StatusOK, w.Code)
}

// TestBorrowUploadsMissingField returns an empty, usable view.
func TestBorrowUploadsMissingField(t *testing.T) {
	router := newUploadRouter(t, 0)
	router.POST("/upload", func(c *Context) {
		view, err := c.BorrowUploads("absent")
		require.NoError(t, err)
		assert.Equal(t, 0, view.Len())
	})
	router.ServeHTTP(httptest.NewRecorder(),
		buildUploadRequest(t, uploadPart{"file", "a.txt", []byte("x")}))
}

// TestDetachValidation covers nil context and negative/zero budgets.
func TestDetachValidation(t *testing.T) {
	router := newUploadRouter(t, 0)
	router.POST("/upload", func(c *Context) {
		view, err := c.BorrowUploads("file")
		require.NoError(t, err)

		_, err = view.Detach(nil, t.TempDir(), 10)
		assert.Error(t, err)

		_, err = view.Detach(context.Background(), t.TempDir(), -1)
		assert.Error(t, err)

		// Zero budget permits empty files.
		empty, err := c.BorrowUploads("empty")
		require.NoError(t, err)
		set, err := empty.Detach(context.Background(), t.TempDir(), 0)
		require.NoError(t, err)
		require.Equal(t, 1, set.Len())
		h, err := set.Retain()
		require.NoError(t, err)
		r, err := h.Open(0)
		require.NoError(t, err)
		assert.Empty(t, readAll(t, r))
		require.NoError(t, r.Close())
		require.NoError(t, h.Close())
	})
	router.ServeHTTP(httptest.NewRecorder(), buildUploadRequest(t,
		uploadPart{"file", "a.txt", []byte("data")},
		uploadPart{"empty", "empty.txt", []byte{}},
	))
}

// TestDetachBudgetOverflow counts actual bytes, rejects the overflow and leaves
// no temporary resources behind.
func TestDetachBudgetOverflow(t *testing.T) {
	tempRoot := t.TempDir()
	router := newUploadRouter(t, 0)
	router.POST("/upload", func(c *Context) {
		view, err := c.BorrowUploads("file")
		require.NoError(t, err)
		// Budget covers the first file but not the second.
		_, err = view.Detach(context.Background(), tempRoot, 4)
		assert.Error(t, err)
		c.Status(http.StatusOK)
	})
	router.ServeHTTP(httptest.NewRecorder(), buildUploadRequest(t,
		uploadPart{"file", "a.txt", []byte("aaaa")},
		uploadPart{"file", "b.txt", []byte("bbbb")},
	))

	entries, err := os.ReadDir(tempRoot)
	require.NoError(t, err)
	assert.Empty(t, entries, "failed detach must leave no temp directory")
}

// TestDetachIndependentOfRequest covers both memory-resident and disk-spilled
// multipart files, and proves the handover survives multipart cleanup and the
// end of the request with byte-identical content.
func TestDetachIndependentOfRequest(t *testing.T) {
	for _, tc := range []struct {
		name      string
		maxMemory int64
	}{
		{name: "memory resident", maxMemory: 32 << 20},
		{name: "disk spilled", maxMemory: 1},
	} {
		t.Run(tc.name, func(t *testing.T) {
			tempRoot := t.TempDir()
			router := newUploadRouter(t, tc.maxMemory)
			var handle *UploadHandle
			var detachedDir string
			router.POST("/upload", func(c *Context) {
				view, err := c.BorrowUploads("file")
				require.NoError(t, err)
				set, err := view.Detach(context.Background(), tempRoot, 1<<20)
				require.NoError(t, err)
				detachedDir = set.Dir()

				// Simulate net/http finishing the request: the originals can be
				// removed without affecting the detached set.
				require.NoError(t, c.Request.MultipartForm.RemoveAll())

				handle, err = set.Retain()
				require.NoError(t, err)
			})
			router.ServeHTTP(httptest.NewRecorder(), buildUploadRequest(t,
				uploadPart{"file", "evil/name.txt", []byte("detached-bytes")},
			))

			require.NotNil(t, handle)
			meta, err := handle.File(0)
			require.NoError(t, err)
			// net/http already reduces the client name to its base element; the
			// point is that it is kept as metadata and never used as a path.
			assert.Equal(t, "name.txt", meta.Filename)

			// Every backing file has a generated random name: nothing derived
			// from the client filename appears on disk.
			diskNames, err := os.ReadDir(detachedDir)
			require.NoError(t, err)
			require.Len(t, diskNames, 1)
			assert.NotEqual(t, meta.Filename, diskNames[0].Name())
			assert.Len(t, diskNames[0].Name(), 32) // 16 random bytes, hex encoded

			r, err := handle.Open(0)
			require.NoError(t, err)
			assert.Equal(t, []byte("detached-bytes"), readAll(t, r))
			require.NoError(t, r.Close())

			// Cancelling the now-finished request context cannot touch the set.
			require.NoError(t, handle.Close())
			_, err = os.Stat(detachedDir)
			assert.True(t, errors.Is(err, os.ErrNotExist), "directory must be reaped")
		})
	}
}

// TestDetachCallerContextCancelled rejects a pre-cancelled context and removes
// everything it may have created.
func TestDetachCallerContextCancelled(t *testing.T) {
	tempRoot := t.TempDir()
	router := newUploadRouter(t, 0)
	router.POST("/upload", func(c *Context) {
		view, err := c.BorrowUploads("file")
		require.NoError(t, err)
		ctx, cancel := context.WithCancel(c.Request.Context())
		cancel()
		_, err = view.Detach(ctx, tempRoot, 1<<20)
		assert.ErrorIs(t, err, context.Canceled)
	})
	router.ServeHTTP(httptest.NewRecorder(),
		buildUploadRequest(t, uploadPart{"file", "a.txt", []byte("data")}))

	entries, err := os.ReadDir(tempRoot)
	require.NoError(t, err)
	assert.Empty(t, entries)
}

// TestDetachAfterLifetimeEnded deterministically checks the lifecycle error
// path when the borrow has already ended.
func TestDetachAfterLifetimeEnded(t *testing.T) {
	router := newUploadRouter(t, 0)
	var view *UploadView
	router.POST("/upload", func(c *Context) {
		var err error
		view, err = c.BorrowUploads("file")
		require.NoError(t, err)
	})
	router.ServeHTTP(httptest.NewRecorder(),
		buildUploadRequest(t, uploadPart{"file", "a.txt", []byte("data")}))

	_, err := view.Detach(context.Background(), t.TempDir(), 1<<20)
	assert.ErrorIs(t, err, ErrUploadLifetime)
}

// TestDetachRacesRequestEnd repeatedly interleaves handover with request
// cancellation. Every round must end in either a complete readable set or an
// error with zero leftovers.
func TestDetachRacesRequestEnd(t *testing.T) {
	const rounds = 40
	for range rounds {
		tempRoot := t.TempDir()
		router := newUploadRouter(t, 1)
		payload := bytes.Repeat([]byte("z"), 128*1024)
		var set *UploadSet
		var detErr error
		var wg sync.WaitGroup
		wg.Add(1)
		router.POST("/upload", func(c *Context) {
			view, err := c.BorrowUploads("file")
			require.NoError(t, err)
			wg.Done()
			set, detErr = view.Detach(c.Request.Context(), tempRoot, 1<<20)
		})

		req := buildUploadRequest(t, uploadPart{"file", "big.bin", payload})
		ctx, cancel := context.WithCancel(req.Context())
		req = req.WithContext(ctx)
		go func() {
			wg.Wait()
			cancel()
		}()
		router.ServeHTTP(httptest.NewRecorder(), req)

		if detErr != nil {
			assert.True(t, errors.Is(detErr, ErrUploadLifetime) || errors.Is(detErr, context.Canceled),
				"unexpected error: %v", detErr)
			entries, err := os.ReadDir(tempRoot)
			require.NoError(t, err)
			assert.Empty(t, entries)
			continue
		}
		require.NotNil(t, set)
		h, err := set.Retain()
		require.NoError(t, err)
		r, err := h.Open(0)
		require.NoError(t, err)
		assert.Equal(t, payload, readAll(t, r))
		require.NoError(t, r.Close())
		require.NoError(t, h.Close())
		_, err = os.Stat(set.Dir())
		assert.True(t, errors.Is(err, os.ErrNotExist))
	}
}

// TestUploadHandleSharingAndReclaim exercises Retain: independent handles over
// one shared copy, closed handles refusing further use, outstanding readers
// keeping the files readable, and reclamation after the last reader closes.
func TestUploadHandleSharingAndReclaim(t *testing.T) {
	tempRoot := t.TempDir()
	router := newUploadRouter(t, 0)
	var h1, h2 *UploadHandle
	var dir string
	router.POST("/upload", func(c *Context) {
		view, err := c.BorrowUploads("file")
		require.NoError(t, err)
		set, err := view.Detach(context.Background(), tempRoot, 1<<20)
		require.NoError(t, err)
		dir = set.Dir()
		h1, err = set.Retain()
		require.NoError(t, err)
		h2, err = h1.Retain()
		require.NoError(t, err)
	})
	router.ServeHTTP(httptest.NewRecorder(),
		buildUploadRequest(t, uploadPart{"file", "a.txt", []byte("shared-bytes")}))

	// Both handles open the same file independently; no extra copy is made.
	r1, err := h1.Open(0)
	require.NoError(t, err)
	r2, err := h2.Open(0)
	require.NoError(t, err)
	assert.Equal(t, []byte("shared-bytes"), readAll(t, r1))
	assert.Equal(t, []byte("shared-bytes"), readAll(t, r2))

	// Closing h1 does not affect h2 or the open readers.
	require.NoError(t, h1.Close())
	require.NoError(t, h1.Close()) // idempotent
	_, err = h1.Open(0)
	assert.ErrorIs(t, err, ErrUploadLifetime)
	_, err = h1.Retain()
	assert.ErrorIs(t, err, ErrUploadLifetime)

	r3, err := h2.Open(0)
	require.NoError(t, err)

	// Last handle closes: new reads are refused but existing readers survive.
	require.NoError(t, h2.Close())
	_, err = h2.Open(0)
	assert.ErrorIs(t, err, ErrUploadLifetime)
	// r3 was opened before the last handle closed and is still fully readable.
	assert.Equal(t, []byte("shared-bytes"), readAll(t, r3))

	_, err = os.Stat(dir)
	require.NoError(t, err, "directory stays while readers are open")

	require.NoError(t, r1.Close())
	require.NoError(t, r2.Close())
	_, err = os.Stat(dir)
	require.NoError(t, err, "directory stays while the last reader is open")
	require.NoError(t, r3.Close())

	_, err = os.Stat(dir)
	assert.True(t, errors.Is(err, os.ErrNotExist), "last reader close reaps the directory")
}

// TestUploadHandleRetainCloseRace hammers Retain/Open against Close to verify
// no use-after-remove or resurrection is possible (run under -race).
func TestUploadHandleRetainCloseRace(t *testing.T) {
	tempRoot := t.TempDir()
	router := newUploadRouter(t, 0)
	var set *UploadSet
	router.POST("/upload", func(c *Context) {
		view, err := c.BorrowUploads("file")
		require.NoError(t, err)
		set, err = view.Detach(context.Background(), tempRoot, 1<<20)
		require.NoError(t, err)
	})
	router.ServeHTTP(httptest.NewRecorder(),
		buildUploadRequest(t, uploadPart{"file", "a.txt", []byte("race-bytes")}))

	const workers = 8
	var wg sync.WaitGroup
	barrier := make(chan struct{})
	handles := make(chan *UploadHandle, workers*4)
	for range workers {
		wg.Add(1)
		go func() {
			defer wg.Done()
			<-barrier
			for range 200 {
				h, err := set.Retain()
				if err != nil {
					assert.ErrorIs(t, err, ErrUploadLifetime)
					return
				}
				handles <- h
				r, err := h.Open(0)
				if err == nil {
					assert.Equal(t, []byte("race-bytes"), readAll(t, r))
					_ = r.Close()
				} else {
					assert.ErrorIs(t, err, ErrUploadLifetime)
				}
			}
		}()
	}

	close(barrier)
	// Concurrently close every handle that gets handed out.
	closerDone := make(chan struct{})
	go func() {
		for h := range handles {
			_ = h.Close()
		}
		close(closerDone)
	}()

	wg.Wait()
	// The workers may still hold unclosed handles; drain and close them.
	time.Sleep(10 * time.Millisecond)
	close(handles)
	<-closerDone

	_, err := os.Stat(set.Dir())
	assert.True(t, errors.Is(err, os.ErrNotExist), "everything released reaps the directory")
}

// TestDetachMultipleFilesAndReopen verifies multi-file sets and repeated opens.
func TestDetachMultipleFilesAndReopen(t *testing.T) {
	tempRoot := t.TempDir()
	router := newUploadRouter(t, 0)
	var handle *UploadHandle
	router.POST("/upload", func(c *Context) {
		view, err := c.BorrowUploads("file")
		require.NoError(t, err)
		assert.Equal(t, 2, view.Len())
		set, err := view.Detach(context.Background(), tempRoot, 1<<20)
		require.NoError(t, err)
		handle, err = set.Retain()
		require.NoError(t, err)
	})
	router.ServeHTTP(httptest.NewRecorder(), buildUploadRequest(t,
		uploadPart{"file", "one.txt", []byte("one")},
		uploadPart{"file", "two.txt", []byte("two-two")},
	))
	require.Equal(t, 2, handle.Len())
	r0, err := handle.Open(0)
	require.NoError(t, err)
	assert.Equal(t, []byte("one"), readAll(t, r0))
	require.NoError(t, r0.Close())
	r1, err := handle.Open(1)
	require.NoError(t, err)
	assert.Equal(t, []byte("two-two"), readAll(t, r1))
	require.NoError(t, r1.Close())
	require.NoError(t, handle.Close())
}
