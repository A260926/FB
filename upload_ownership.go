// Copyright 2024 The Gin Authors. All rights reserved.
// Use of this source code is governed by a MIT style
// license that can be found in the LICENSE file.

package gin

import (
	"context"
	"crypto/rand"
	"encoding/hex"
	"errors"
	"fmt"
	"io"
	"mime/multipart"
	"os"
	"path/filepath"
	"sync"
)

// ErrUploadLifetime is returned by the upload borrowing and ownership APIs once
// the request-scoped lifetime of a borrowed view (or the lifetime of a detached
// ownership handle) has ended. Callers can detect it with errors.Is.
var ErrUploadLifetime = errors.New("gin: upload view or handle is no longer valid")

// UploadedFile describes one file exposed through a borrowed upload view or a
// detached ownership set. Filename is the client-provided name kept as display
// metadata only; it is never used to build filesystem paths.
type UploadedFile struct {
	// Field is the multipart form field name the file was submitted under.
	Field string
	// Index is the zero-based position of the file among all files of Field,
	// preserving the order in which the client sent them.
	Index int
	// Filename is the name parsed from the multipart part.
	Filename string
}

// uploadSession tracks every UploadView borrowed within a single ServeHTTP
// call. The session ends when ServeHTTP returns or the request context is
// cancelled, whichever happens first. Re-entrant dispatch through
// HandleContext and an explicit Abort do not end it.
type uploadSession struct {
	ctx context.Context
	end context.CancelFunc

	once   sync.Once
	mu     sync.Mutex
	views  []*UploadView
	closed bool
}

func newUploadSession(reqCtx context.Context) *uploadSession {
	if reqCtx == nil {
		reqCtx = context.Background()
	}
	ctx, end := context.WithCancel(reqCtx)
	s := &uploadSession{ctx: ctx, end: end}
	// A cancelled request context ends every borrowed view at the same moment,
	// even if ServeHTTP itself has not returned yet.
	context.AfterFunc(ctx, s.invalidate)
	return s
}

// invalidate closes every reader opened through the borrowed views. Readers and
// temporary files owned by the application through FormFile/MultipartForm, and
// the multipart form itself, are deliberately left to the existing request
// flow.
func (s *uploadSession) invalidate() {
	s.once.Do(func() {
		s.mu.Lock()
		views := s.views
		s.closed = true
		s.mu.Unlock()
		for _, v := range views {
			v.closeReaders()
		}
	})
}

// UploadView is a request-scoped, read-only view over the files submitted under
// one multipart form field. It does not copy the uploads and does not take
// ownership of resources opened through FormFile or MultipartForm.
//
// A view and every reader obtained from it stay valid only until the enclosing
// ServeHTTP call returns or the request context is cancelled, whichever happens
// first. Detach hands an independent, owned copy of the files over to work that
// outlives the request.
type UploadView struct {
	session *uploadSession
	files   []*multipart.FileHeader
	meta    []UploadedFile

	mu      sync.Mutex
	readers []*borrowedReader
	closed  bool
}

// BorrowUploads borrows a request-scoped view over all files submitted under the
// multipart form field. Files remain in their original order and keep the
// filenames parsed from the request; each reader opened through the view has an
// independent read position.
//
// The view reuses the request's existing multipart parsing and never copies the
// uploaded files, nor does it take over resources the application already opened
// through FormFile or MultipartForm. It is valid only until ServeHTTP returns or
// the request context is cancelled. Calling BorrowUploads on a Context obtained
// from Copy follows the original request's lifetime.
func (c *Context) BorrowUploads(field string) (*UploadView, error) {
	if c == nil || c.Request == nil {
		return nil, errors.New("gin: BorrowUploads called without a request")
	}
	if err := c.Request.ParseMultipartForm(c.engine.MaxMultipartMemory); err != nil {
		return nil, err
	}
	headers := c.Request.MultipartForm.File[field]

	session := c.uploadLifetime
	if session == nil {
		// Borrowing outside of Engine.ServeHTTP (for example a unit test using
		// CreateTestContext) gets a session bound to the request context alone.
		session = newUploadSession(c.Request.Context())
		c.uploadLifetime = session
	}

	view := &UploadView{
		session: session,
		files:   make([]*multipart.FileHeader, len(headers)),
		meta:    make([]UploadedFile, len(headers)),
	}
	copy(view.files, headers)
	for i, fh := range headers {
		view.meta[i] = UploadedFile{Field: field, Index: i, Filename: fh.Filename}
	}

	session.mu.Lock()
	defer session.mu.Unlock()
	if session.closed {
		// The request already ended: never hand out a view that could be used.
		return nil, ErrUploadLifetime
	}
	session.views = append(session.views, view)
	return view, nil
}

// Len returns the number of files available through the view.
func (v *UploadView) Len() int { return len(v.files) }

// File returns the display metadata of the file at index.
func (v *UploadView) File(index int) (UploadedFile, error) {
	if index < 0 || index >= len(v.meta) {
		return UploadedFile{}, fmt.Errorf("gin: upload index %d out of range [0,%d)", index, len(v.meta))
	}
	return v.meta[index], nil
}

// Open opens the file at index for reading. Each call returns an independent
// reader positioned at the start of the file; readers opened through the view
// are closed automatically when the request ends, and may also be closed
// explicitly (Close is idempotent).
func (v *UploadView) Open(index int) (io.ReadCloser, error) {
	if index < 0 || index >= len(v.files) {
		return nil, fmt.Errorf("gin: upload index %d out of range [0,%d)", index, len(v.files))
	}
	v.mu.Lock()
	if v.closed {
		v.mu.Unlock()
		return nil, ErrUploadLifetime
	}
	f, err := v.files[index].Open()
	if err != nil {
		v.mu.Unlock()
		return nil, err
	}
	r := &borrowedReader{view: v, file: f}
	v.readers = append(v.readers, r)
	v.mu.Unlock()
	return r, nil
}

func (v *UploadView) closeReaders() {
	v.mu.Lock()
	readers := v.readers
	v.readers = nil
	v.closed = true
	v.mu.Unlock()
	for _, r := range readers {
		r.close()
	}
}

func (v *UploadView) removeReader(r *borrowedReader) {
	v.mu.Lock()
	for i, candidate := range v.readers {
		if candidate == r {
			v.readers = append(v.readers[:i], v.readers[i+1:]...)
			break
		}
	}
	v.mu.Unlock()
}

// borrowedReader wraps a multipart file opened through an UploadView. Close is
// safe to call repeatedly and after the view's lifetime has ended.
type borrowedReader struct {
	view *UploadView
	mu   sync.Mutex
	file multipart.File
}

func (r *borrowedReader) Read(p []byte) (int, error) {
	r.mu.Lock()
	defer r.mu.Unlock()
	if r.file == nil {
		return 0, ErrUploadLifetime
	}
	return r.file.Read(p)
}

func (r *borrowedReader) Close() error { return r.close() }

func (r *borrowedReader) close() error {
	r.mu.Lock()
	file := r.file
	r.file = nil
	r.mu.Unlock()
	if file == nil {
		return nil
	}
	r.view.removeReader(r)
	return file.Close()
}

// errUploadBudget marks an overflow of the Detach byte budget.
var errUploadBudget = errors.New("upload byte budget exceeded")

// Detach copies all files of the view into a random subdirectory of tempRoot
// owned exclusively by the returned UploadSet, so they survive the end of the
// request without retaining the Context, Request or multipart.FileHeader.
//
// maxBytes is a budget measured against the bytes actually read from every
// selected file (FileHeader.Size is not trusted). A negative budget is rejected;
// a zero budget only permits empty files. On any failure — copy error, budget
// overflow, ctx cancellation, or the end of the borrow lifetime — every
// resource created by the call is removed and no partial set is returned. A
// completed handover is independent of the request: cancelling it afterwards has
// no effect on the returned set.
func (v *UploadView) Detach(ctx context.Context, tempRoot string, maxBytes int64) (*UploadSet, error) {
	if ctx == nil {
		return nil, errors.New("gin: Detach requires a non-nil context")
	}
	if maxBytes < 0 {
		return nil, errors.New("gin: Detach requires a non-negative byte budget")
	}
	if err := ctx.Err(); err != nil {
		return nil, err
	}

	dir, err := os.MkdirTemp(tempRoot, "gin-upload-*")
	if err != nil {
		return nil, err
	}
	cleanup := true
	defer func() {
		if cleanup {
			_ = os.RemoveAll(dir)
		}
	}()

	// Ending the borrow lifetime cancels the local copy context; the caller's
	// own context cancellation does the same. Neither disturbs other views
	// borrowed during the request.
	copyCtx, cancel := context.WithCancel(ctx)
	defer cancel()
	stopWatching := context.AfterFunc(v.session.ctx, cancel)
	defer stopWatching()

	set := &UploadSet{dir: dir, meta: make([]UploadedFile, len(v.meta))}
	copy(set.meta, v.meta)
	set.files = make([]*ownedFile, len(v.files))

	var total int64
	for i := range v.files {
		src, err := v.Open(i)
		if err != nil {
			return nil, mapLifetimeError(err)
		}
		reader := src.(*borrowedReader)
		// Unblock an in-flight read as soon as the copy is meant to stop.
		stopReader := context.AfterFunc(copyCtx, func() { _ = reader.Close() })

		dstPath := filepath.Join(dir, randomName())
		dst, err := os.OpenFile(dstPath, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0o600)
		if err != nil {
			stopReader()
			_ = reader.Close()
			return nil, err
		}

		writer := &budgetWriter{w: dst, remaining: maxBytes - total}
		n, copyErr := io.Copy(writer, reader)
		total += n
		closeErr := dst.Close()
		stopReader()
		_ = reader.Close()
		if copyErr != nil {
			if errors.Is(copyErr, errUploadBudget) {
				return nil, fmt.Errorf("gin: detached uploads exceed %d byte budget: %w", maxBytes, errUploadBudget)
			}
			return nil, v.detachInterruptError(ctx, copyErr)
		}
		if closeErr != nil {
			return nil, closeErr
		}
		set.files[i] = &ownedFile{path: dstPath}
	}

	// A completed copy can still lose the race against an ending lifetime or a
	// caller cancellation; never hand over a set in that window.
	if err := v.session.ctx.Err(); err != nil {
		return nil, ErrUploadLifetime
	}
	if err := ctx.Err(); err != nil {
		return nil, err
	}

	cleanup = false
	return set, nil
}

// detachInterruptError maps a copy failure to the most precise lifecycle cause:
// the borrow ending wins over a caller cancellation, which in turn wins over the
// raw read error (typically a closed multipart file).
func (v *UploadView) detachInterruptError(ctx context.Context, copyErr error) error {
	if err := v.session.ctx.Err(); err != nil {
		return ErrUploadLifetime
	}
	if err := ctx.Err(); err != nil {
		return err
	}
	return mapLifetimeError(copyErr)
}

// mapLifetimeError normalizes failures coming from an expired view into the
// documented lifecycle error without hiding other failures.
func mapLifetimeError(err error) error {
	if errors.Is(err, ErrUploadLifetime) {
		return ErrUploadLifetime
	}
	return err
}

// budgetWriter fails once more than remaining bytes are written.
type budgetWriter struct {
	w         io.Writer
	remaining int64
}

func (b *budgetWriter) Write(p []byte) (int, error) {
	if int64(len(p)) > b.remaining {
		return 0, errUploadBudget
	}
	n, err := b.w.Write(p)
	b.remaining -= int64(n)
	return n, err
}

func randomName() string {
	var b [16]byte
	if _, err := rand.Read(b[:]); err != nil {
		// crypto/rand failing is not recoverable; keep the panic explicit rather
		// than silently reusing a predictable name.
		panic(err)
	}
	return hex.EncodeToString(b[:])
}

// UploadSet is an independently owned, read-only collection of files detached
// from a request. It owns one random directory under the application-provided
// temp root and never references the originating Context, Request or
// multipart.FileHeader.
type UploadSet struct {
	dir   string
	files []*ownedFile
	meta  []UploadedFile

	mu      sync.Mutex
	handles int
	readers int
	closed  bool
}

// Retain creates an independent ownership handle over the same files without
// copying them. Every returned handle must eventually be closed; the underlying
// directory is reclaimed only after the last handle closes and every reader
// opened through the handles has been closed.
func (s *UploadSet) Retain() (*UploadHandle, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.closed {
		return nil, ErrUploadLifetime
	}
	s.handles++
	return &UploadHandle{set: s}, nil
}

// Len reports the number of files in the set.
func (s *UploadSet) Len() int { return len(s.files) }

// Dir reports the private directory backing the set. It is removed once the
// last handle and all readers are released.
func (s *UploadSet) Dir() string { return s.dir }

func (s *UploadSet) openReader() bool {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.closed {
		return false
	}
	s.readers++
	return true
}

func (s *UploadSet) releaseReader() {
	s.mu.Lock()
	s.readers--
	reap := s.closed && s.handles == 0 && s.readers == 0
	s.mu.Unlock()
	if reap {
		_ = os.RemoveAll(s.dir)
	}
}

// handleClosed marks one handle as released. Once every handle is closed no new
// reads are accepted; the directory is reclaimed when the last reader closes.
func (s *UploadSet) handleClosed() {
	s.mu.Lock()
	s.handles--
	if s.handles == 0 {
		s.closed = true
	}
	reap := s.closed && s.handles == 0 && s.readers == 0
	s.mu.Unlock()
	if reap {
		_ = os.RemoveAll(s.dir)
	}
}

// UploadHandle is one Close-able ownership claim over an UploadSet. Multiple
// handles share the same underlying read-only files without copying them.
type UploadHandle struct {
	set    *UploadSet
	mu     sync.Mutex
	closed bool
}

// Len reports the number of files accessible through the handle.
func (h *UploadHandle) Len() int { return h.set.Len() }

// File returns the display metadata of the file at index.
func (h *UploadHandle) File(index int) (UploadedFile, error) {
	if index < 0 || index >= len(h.set.meta) {
		return UploadedFile{}, fmt.Errorf("gin: upload index %d out of range [0,%d)", index, len(h.set.meta))
	}
	return h.set.meta[index], nil
}

// Open opens the file at index for reading. Each call returns an independent
// reader positioned at the start of the file. A reader opened before the
// originating handle is closed stays readable until its own Close; the shared
// files are reclaimed only after every handle and every reader is released.
func (h *UploadHandle) Open(index int) (io.ReadCloser, error) {
	if index < 0 || index >= len(h.set.files) {
		return nil, fmt.Errorf("gin: upload index %d out of range [0,%d)", index, len(h.set.files))
	}
	h.mu.Lock()
	if h.closed {
		h.mu.Unlock()
		return nil, ErrUploadLifetime
	}
	h.mu.Unlock()

	if !h.set.openReader() {
		return nil, ErrUploadLifetime
	}
	f, err := os.Open(h.set.files[index].path)
	if err != nil {
		h.set.releaseReader()
		return nil, err
	}
	return &ownedReader{file: f, set: h.set}, nil
}

// Retain creates another independent handle over the same files. It fails once
// the receiving handle has been closed.
func (h *UploadHandle) Retain() (*UploadHandle, error) {
	h.mu.Lock()
	defer h.mu.Unlock()
	if h.closed {
		return nil, ErrUploadLifetime
	}
	return h.set.Retain()
}

// Close releases the handle. It is safe to call repeatedly. Closing one handle
// never affects other handles or readers already opened; a closed handle cannot
// be reopened or retained.
func (h *UploadHandle) Close() error {
	h.mu.Lock()
	if h.closed {
		h.mu.Unlock()
		return nil
	}
	h.closed = true
	h.mu.Unlock()
	h.set.handleClosed()
	return nil
}

// ownedFile is one read-only file backing an UploadSet.
type ownedFile struct {
	path string
}

// ownedReader is a read-only file opened through an UploadHandle.
type ownedReader struct {
	file *os.File
	set  *UploadSet
	once sync.Once
}

func (r *ownedReader) Read(p []byte) (int, error) { return r.file.Read(p) }

// Seek positions the underlying read-only file. It exists because detached
// uploads are regular files and support random access.
func (r *ownedReader) Seek(offset int64, whence int) (int64, error) {
	return r.file.Seek(offset, whence)
}

func (r *ownedReader) Close() error {
	var err error
	r.once.Do(func() {
		err = r.file.Close()
		r.set.releaseReader()
	})
	return err
}
