// Copyright IBM Corp. 2020, 2025
// SPDX-License-Identifier: MPL-2.0

package main

import (
	"errors"
	"math/rand"
	"sort"
	"sync"

	"github.com/hashicorp/raft-wal/fs"
	"github.com/hashicorp/raft-wal/types"
)

var errCrashed = errors.New("powercut: simulated power loss")

// crashFS wraps the real OS filesystem. Every write lands in the real file
// immediately, but the content each page had at the last Sync is remembered.
// When the simulated power loss happens, every page that was written since its
// file's last Sync independently either keeps the new bytes or goes back to
// what was durable before, which is how a disk that doesn't promise ordered or
// atomic multi-page writes behaves.
type crashFS struct {
	inner    *fs.FS
	pageSize int64

	mu      sync.Mutex
	ops     int
	crashAt int
	crashed bool
	files   []*crashFile
}

func newCrashFS(pageSize int64, crashAt int) *crashFS {
	return &crashFS{inner: fs.New(), pageSize: pageSize, crashAt: crashAt}
}

// tick counts one mutating operation and reports whether the machine is
// already down. The operation that reaches crashAt is allowed to run (it is the
// one in flight when power is cut) but everything after it fails.
func (c *crashFS) tick() (allow bool, last bool) {
	c.mu.Lock()
	defer c.mu.Unlock()
	if c.crashed {
		return false, false
	}
	c.ops++
	if c.crashAt > 0 && c.ops >= c.crashAt {
		c.crashed = true
		return true, true
	}
	return true, false
}

func (c *crashFS) isCrashed() bool {
	c.mu.Lock()
	defer c.mu.Unlock()
	return c.crashed
}

func (c *crashFS) forceCrash() {
	c.mu.Lock()
	c.crashed = true
	c.mu.Unlock()
}

func (c *crashFS) ListDir(dir string) ([]string, error) { return c.inner.ListDir(dir) }

func (c *crashFS) Create(dir, name string, size uint64) (types.WritableFile, error) {
	allow, _ := c.tick()
	if !allow {
		return nil, errCrashed
	}
	f, err := c.inner.Create(dir, name, size)
	if err != nil {
		return nil, err
	}
	cf := &crashFile{fs: c, f: f, dirty: map[int64][]byte{}}
	c.mu.Lock()
	c.files = append(c.files, cf)
	c.mu.Unlock()
	return cf, nil
}

func (c *crashFS) Delete(dir, name string) error {
	allow, _ := c.tick()
	if !allow {
		return errCrashed
	}
	return c.inner.Delete(dir, name)
}

func (c *crashFS) OpenReader(dir, name string) (types.ReadableFile, error) {
	return c.inner.OpenReader(dir, name)
}

func (c *crashFS) OpenWriter(dir, name string) (types.WritableFile, error) {
	f, err := c.inner.OpenWriter(dir, name)
	if err != nil {
		return nil, err
	}
	cf := &crashFile{fs: c, f: f, dirty: map[int64][]byte{}}
	c.mu.Lock()
	c.files = append(c.files, cf)
	c.mu.Unlock()
	return cf, nil
}

// powerLoss reverts a random subset of unsynced pages and closes every file.
// It returns how many pages were reverted.
func (c *crashFS) powerLoss(rng *rand.Rand) int {
	c.forceCrash()
	c.mu.Lock()
	files := c.files
	c.files = nil
	c.mu.Unlock()
	reverted := 0
	for _, cf := range files {
		reverted += cf.tear(rng)
		cf.f.Close()
	}
	return reverted
}

type crashFile struct {
	fs *crashFS
	mu sync.Mutex
	f  types.WritableFile
	// page offset -> content of that page at the last successful Sync
	dirty map[int64][]byte
}

func (f *crashFile) ReadAt(p []byte, off int64) (int, error) { return f.f.ReadAt(p, off) }

func (f *crashFile) WriteAt(p []byte, off int64) (int, error) {
	allow, _ := f.fs.tick()
	if !allow {
		return 0, errCrashed
	}
	f.mu.Lock()
	ps := f.fs.pageSize
	for pg := (off / ps) * ps; pg < off+int64(len(p)); pg += ps {
		if _, ok := f.dirty[pg]; ok {
			continue
		}
		old := make([]byte, ps)
		n, _ := f.f.ReadAt(old, pg)
		f.dirty[pg] = old[:n]
	}
	f.mu.Unlock()
	return f.f.WriteAt(p, off)
}

func (f *crashFile) Sync() error {
	allow, last := f.fs.tick()
	if !allow || last {
		// Power went out before the flush completed.
		return errCrashed
	}
	// Durability is simulated: once Sync returns, the pages written so far are
	// considered on disk. Skipping the real fsync keeps the soak fast.
	f.mu.Lock()
	f.dirty = map[int64][]byte{}
	f.mu.Unlock()
	return nil
}

func (f *crashFile) Close() error {
	if f.fs.isCrashed() {
		return nil
	}
	return f.f.Close()
}

func (f *crashFile) tear(rng *rand.Rand) int {
	f.mu.Lock()
	defer f.mu.Unlock()
	pages := make([]int64, 0, len(f.dirty))
	for pg := range f.dirty {
		pages = append(pages, pg)
	}
	sort.Slice(pages, func(i, j int) bool { return pages[i] < pages[j] })
	n := 0
	for _, pg := range pages {
		if rng.Intn(2) == 0 {
			continue
		}
		old := f.dirty[pg]
		buf := make([]byte, f.fs.pageSize)
		copy(buf, old)
		f.f.WriteAt(buf, pg)
		n++
	}
	f.dirty = map[int64][]byte{}
	return n
}

// crashMeta keeps the WAL's meta state in process memory, standing in for a
// crash-safe store such as bolt: a commit either fully happens or not at all,
// but it still counts as an operation the power cut can land on. The state
// survives simulated power loss because it lives outside the crashed instance.
type crashMeta struct {
	fs  *crashFS
	dir string
}

type metaFile struct {
	State  types.PersistentState
	Stable map[string][]byte
}

var (
	metaMu   sync.Mutex
	metaDisk = map[string]*metaFile{}
)

func (m *crashMeta) Load(dir string) (types.PersistentState, error) {
	metaMu.Lock()
	defer metaMu.Unlock()
	m.dir = dir
	mf, ok := metaDisk[dir]
	if !ok {
		mf = &metaFile{Stable: map[string][]byte{}}
		metaDisk[dir] = mf
	}
	return copyState(mf.State), nil
}

func copyState(s types.PersistentState) types.PersistentState {
	out := s
	out.Segments = append([]types.SegmentInfo(nil), s.Segments...)
	return out
}

func (m *crashMeta) CommitState(s types.PersistentState) error {
	allow, last := m.fs.tick()
	if !allow || last {
		return errCrashed
	}
	metaMu.Lock()
	defer metaMu.Unlock()
	metaDisk[m.dir].State = copyState(s)
	return nil
}

func (m *crashMeta) GetStable(key []byte) ([]byte, error) {
	metaMu.Lock()
	defer metaMu.Unlock()
	return metaDisk[m.dir].Stable[string(key)], nil
}

func (m *crashMeta) SetStable(key, value []byte) error {
	allow, last := m.fs.tick()
	if !allow || last {
		return errCrashed
	}
	metaMu.Lock()
	defer metaMu.Unlock()
	metaDisk[m.dir].Stable[string(key)] = append([]byte(nil), value...)
	return nil
}

func (m *crashMeta) Close() error { return nil }
