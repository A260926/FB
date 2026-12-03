// SPDX-License-Identifier: BSD-3-Clause

// Copyright (C) 2026 SUSE LLC. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package tests

import (
	"os"
	"sync"
	"testing"

	securejoin "github.com/cyphar/filepath-securejoin"
)

// closeSpyRoot wraps a real *os.Root and records Close calls while
// delegating every filesystem operation to the genuine os.Root. This lets
// tests assert root ownership (internal roots are closed; borrowed roots
// are not) without replacing the real os.Root read path.
type closeSpyRoot struct {
	*os.Root

	mu     sync.Mutex
	closes int
}

func newCloseSpyRoot(t *testing.T, dir string) *closeSpyRoot {
	t.Helper()
	root, err := os.OpenRoot(dir)
	if err != nil {
		t.Fatalf("os.OpenRoot(%q): %v", dir, err)
	}
	return &closeSpyRoot{Root: root}
}

// Close records the call and then closes the underlying root.
func (s *closeSpyRoot) Close() error {
	s.mu.Lock()
	s.closes++
	s.mu.Unlock()
	return s.Root.Close()
}

func (s *closeSpyRoot) closeCount() int {
	s.mu.Lock()
	defer s.mu.Unlock()
	return s.closes
}

// spyOpener is a [securejoin.RootOpener] double that returns a close spy
// around a real os.Root.
type spyOpener struct {
	mu       sync.Mutex
	opened   int
	lastPath string
	failErr  error
	spy      *closeSpyRoot
}

func (o *spyOpener) OpenRoot(rootPath string) (securejoin.RootHandle, error) {
	o.mu.Lock()
	o.opened++
	o.lastPath = rootPath
	o.mu.Unlock()

	if o.failErr != nil {
		return nil, o.failErr
	}
	root, err := os.OpenRoot(rootPath)
	if err != nil {
		return nil, err
	}
	spy := &closeSpyRoot{Root: root}
	o.mu.Lock()
	o.spy = spy
	o.mu.Unlock()
	return spy, nil
}

func (o *spyOpener) openCount() int {
	o.mu.Lock()
	defer o.mu.Unlock()
	return o.opened
}

func (o *spyOpener) spyRoot() *closeSpyRoot {
	o.mu.Lock()
	defer o.mu.Unlock()
	return o.spy
}

// scriptMeter is a [securejoin.ByteMeter] double that records every actual
// charge and can script a quota failure or a per-charge hook (used to
// cancel the context deterministically mid-read).
type scriptMeter struct {
	mu         sync.Mutex
	charges    []int64
	total      int64
	failAfter  int64 // cumulative total above which Charge fails; -1 disables
	failErr    error
	chargeHook func(n int64)
}

func newScriptMeter() *scriptMeter {
	return &scriptMeter{failAfter: -1}
}

func (m *scriptMeter) Charge(n int64) error {
	m.mu.Lock()
	m.charges = append(m.charges, n)
	m.total += n
	hook := m.chargeHook
	fail := m.failAfter >= 0 && m.total > m.failAfter
	err := m.failErr
	m.mu.Unlock()

	if hook != nil {
		hook(n)
	}
	if fail {
		if err != nil {
			return err
		}
		return errScriptedQuota
	}
	return nil
}

func (m *scriptMeter) Total() int64 {
	m.mu.Lock()
	defer m.mu.Unlock()
	return m.total
}

func (m *scriptMeter) chargeRecords() []int64 {
	m.mu.Lock()
	defer m.mu.Unlock()
	out := make([]int64, len(m.charges))
	copy(out, m.charges)
	return out
}

// observerFunc is a [securejoin.BatchObserver] double built from callbacks.
type observerFunc struct {
	start func(index int, item securejoin.BatchItem)
	done  func(index int, entry securejoin.BatchEntry)
}

func (o *observerFunc) ObserveItemStart(index int, item securejoin.BatchItem) {
	if o.start != nil {
		o.start(index, item)
	}
}

func (o *observerFunc) ObserveItemDone(index int, entry securejoin.BatchEntry) {
	if o.done != nil {
		o.done(index, entry)
	}
}

// recordingVFS is a [securejoin.VFS] adapter double that delegates to the
// standard os implementation while recording the path-string calls made by
// the legacy SecureJoin walker.
type recordingVFS struct {
	mu          sync.Mutex
	lstatCalls  []string
	readlinkHit int
}

func (v *recordingVFS) Lstat(name string) (os.FileInfo, error) {
	v.mu.Lock()
	v.lstatCalls = append(v.lstatCalls, name)
	v.mu.Unlock()
	return os.Lstat(name)
}

func (v *recordingVFS) Readlink(name string) (string, error) {
	v.mu.Lock()
	v.readlinkHit++
	v.mu.Unlock()
	return os.Readlink(name)
}

func (v *recordingVFS) readlinkCalls() int {
	v.mu.Lock()
	defer v.mu.Unlock()
	return v.readlinkHit
}
