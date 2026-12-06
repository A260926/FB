package render

import (
	"io/fs"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"sync"
	"time"
)

// memFileInfo is an in-memory os.FileInfo implementation used by memFS.
type memFileInfo struct {
	name string
	size int64
	dir  bool
}

func (m memFileInfo) Name() string { return m.name }
func (m memFileInfo) Size() int64  { return m.size }
func (m memFileInfo) Mode() fs.FileMode {
	if m.dir {
		return fs.ModeDir | 0o755
	}
	return 0o644
}
func (m memFileInfo) ModTime() time.Time { return time.Time{} }
func (m memFileInfo) IsDir() bool        { return m.dir }
func (m memFileInfo) Sys() interface{}   { return nil }

// memFS is a fully controllable in-memory FileSystem. Tests mutate it and
// explicitly call CompileTemplates to replay updates deterministically,
// without depending on real filesystem watcher timing.
type memFS struct {
	mu    sync.RWMutex
	files map[string][]byte
}

// newMemFS returns an empty in-memory filesystem.
func newMemFS() *memFS {
	return &memFS{files: make(map[string][]byte)}
}

// Write stores content at name, synthesizing any parent directories on Walk.
func (m *memFS) Write(name, content string) {
	m.mu.Lock()
	defer m.mu.Unlock()

	m.files[filepath.ToSlash(name)] = []byte(content)
}

// Remove deletes one file.
func (m *memFS) Remove(name string) {
	m.mu.Lock()
	defer m.mu.Unlock()

	delete(m.files, filepath.ToSlash(name))
}

// ReadFile implements FileSystem.
func (m *memFS) ReadFile(name string) ([]byte, error) {
	m.mu.RLock()
	defer m.mu.RUnlock()

	content, ok := m.files[filepath.ToSlash(name)]
	if !ok {
		return nil, &os.PathError{Op: "open", Path: name, Err: os.ErrNotExist}
	}

	// Return a copy so callers can never mutate stored templates.
	copyOf := make([]byte, len(content))
	copy(copyOf, content)

	return copyOf, nil
}

// Walk implements FileSystem with filepath.Walk-compatible lexical ordering:
// the root is visited first, parents always before their children.
func (m *memFS) Walk(root string, walkFn filepath.WalkFunc) error {
	m.mu.RLock()

	paths := make([]string, 0, len(m.files))

	for name := range m.files {
		if name == root || strings.HasPrefix(name, root+"/") {
			paths = append(paths, name)
		}
	}

	snapshot := make(map[string][]byte, len(paths))
	for _, name := range paths {
		snapshot[name] = m.files[name]
	}

	m.mu.RUnlock()

	dirs := map[string]bool{filepath.ToSlash(root): true}

	for _, name := range paths {
		for dir := filepath.Dir(name); dir != "." && dir != "/" && !dirs[dir]; dir = filepath.Dir(dir) {
			dirs[dir] = true
		}
	}

	entries := make([]string, 0, len(dirs)+len(paths))
	for dir := range dirs {
		entries = append(entries, dir)
	}

	entries = append(entries, paths...)
	sort.Strings(entries)

	for _, entry := range entries {
		if info, ok := dirs[entry]; ok && info {
			if err := walkFn(entry, memFileInfo{name: filepath.Base(entry), dir: true}, nil); err != nil {
				return err
			}

			continue
		}

		content := snapshot[entry]
		info := memFileInfo{name: filepath.Base(entry), size: int64(len(content))}

		if err := walkFn(entry, info, nil); err != nil {
			return err
		}
	}

	return nil
}

// seedMemFSFromDir copies every file under srcDir into m, prefixing each
// relative path with root so the in-memory layout matches the on-disk one.
func seedMemFSFromDir(m *memFS, root, srcDir string) error {
	return filepath.Walk(srcDir, func(filePath string, info os.FileInfo, err error) error {
		if err != nil {
			return err
		}

		if info.IsDir() {
			return nil
		}

		rel, err := filepath.Rel(srcDir, filePath)
		if err != nil {
			return err
		}

		content, err := os.ReadFile(filePath)
		if err != nil {
			return err
		}

		m.Write(filepath.Join(root, rel), string(content))

		return nil
	})
}
