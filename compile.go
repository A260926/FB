package render

import (
	"log"
	"os"
	"path/filepath"
	"sort"
	"strings"

	"github.com/fsnotify/fsnotify"
)

// discoverTemplatesFromDir walks the configured directory through the
// FileSystem abstraction and returns every file matching the configured
// extensions using the same relative naming rule as the Asset loader.
func (r *Render) discoverTemplatesFromDir() ([]templateFile, error) {
	var files []templateFile

	walkErr := r.opt.FileSystem.Walk(r.opt.Directory, func(filePath string, info os.FileInfo, walkRootErr error) error {
		// A missing or unreadable root is reported on the first callback with
		// a nil info; propagate it so startup fails readably instead of
		// compiling an empty generation.
		if walkRootErr != nil && info == nil {
			return walkRootErr
		}

		// Directories are never templates, but Walk still has to descend into
		// them; this also handles directories named like "users.tmpl".
		if info == nil || info.IsDir() {
			return nil
		}

		rel, err := filepath.Rel(r.opt.Directory, filePath)
		if err != nil {
			return err
		}

		name, ok := templateNameFromRel(rel, r.opt.Extensions)
		if !ok {
			return nil
		}

		files = append(files, templateFile{name: name, source: filePath})

		return nil
	})
	if walkErr != nil {
		return nil, walkErr
	}

	return files, nil
}

// discoverTemplatesFromAsset lists the Asset callback's templates. Only names
// under Options.Directory are considered and the directory prefix is stripped
// so assets use identical relative names to the directory walker.
func (r *Render) discoverTemplatesFromAsset() []templateFile {
	var files []templateFile

	for _, assetPath := range r.opt.AssetNames() {
		rel, ok := r.relativeAssetName(assetPath)
		if !ok {
			continue
		}

		name, ok := templateNameFromRel(rel, r.opt.Extensions)
		if !ok {
			continue
		}

		files = append(files, templateFile{name: name, source: assetPath})
	}

	return files
}

// relativeAssetName strips the Options.Directory prefix from an asset name.
func (r *Render) relativeAssetName(assetPath string) (string, bool) {
	dir := strings.ReplaceAll(r.opt.Directory, "\\", "/")
	normalized := strings.ReplaceAll(assetPath, "\\", "/")

	if normalized != dir && !strings.HasPrefix(normalized, dir+"/") {
		return "", false
	}

	rel := strings.TrimPrefix(normalized, dir)
	rel = strings.TrimPrefix(rel, "/")

	return rel, true
}

// partitionTemplates splits discovered files into the shared set and one local
// set per configured page scope. Files outside every scope directory stay
// shared; an error is returned for an invalid scope configuration.
func (r *Render) partitionTemplates(files []templateFile) ([]templateFile, map[string][]templateFile, error) {
	type scopeConfig struct {
		path  string
		entry string
	}

	configs := make([]scopeConfig, 0, len(r.opt.PageScopes))
	scopePaths := make(map[string]bool, len(r.opt.PageScopes))

	for _, scope := range r.opt.PageScopes {
		scopePath := normalizeScopeName(scope.RelativePath)
		entry := normalizeScopeName(scope.Entry)

		if scopePath == "" || scopePath == "." || entry == "" || entry == "." ||
			strings.HasPrefix(scopePath, "..") || strings.Contains(scopePath, "/../") {
			return nil, nil, &ErrTemplateCompile{
				Source: scopePath,
				Err:    os.ErrInvalid,
			}
		}

		if scopePaths[scopePath] {
			return nil, nil, &ErrTemplateCompile{
				Source: scopePath,
				Err:    &os.PathError{Op: "scope", Path: scopePath, Err: os.ErrExist},
			}
		}

		scopePaths[scopePath] = true
		configs = append(configs, scopeConfig{path: scopePath, entry: entry})
	}

	// Deterministic ordering keeps duplicate-definition errors stable across
	// filesystems and map iteration orders.
	sort.Slice(files, func(i, j int) bool {
		return files[i].name < files[j].name
	})

	var shared []templateFile
	scoped := make(map[string][]templateFile, len(configs))

	for _, file := range files {
		owner := ""

		for _, config := range configs {
			if file.name == config.path || strings.HasPrefix(file.name, config.path+"/") {
				owner = config.path

				break
			}
		}

		if owner == "" {
			shared = append(shared, file)

			continue
		}

		scoped[owner] = append(scoped[owner], file)
	}

	return shared, scoped, nil
}

// compileTemplateSet builds a complete new generation without touching any
// published state. The returned set is either fully usable or an error is
// returned and nothing partially compiled leaks to requests.
func (r *Render) compileTemplateSet() (*TemplateSet, error) {
	load := r.templateLoader()

	if r.opt.Asset != nil && r.opt.AssetNames != nil {
		files := r.discoverTemplatesFromAsset()
		if len(files) == 0 {
			return nil, &ErrTemplateCompile{Source: r.opt.Directory, Err: os.ErrNotExist}
		}

		return r.compileDiscovered(files, load)
	}

	files, err := r.discoverTemplatesFromDir()
	if err != nil {
		return nil, &ErrTemplateCompile{Source: r.opt.Directory, Err: err}
	}

	if len(files) == 0 {
		return nil, &ErrTemplateCompile{Source: r.opt.Directory, Err: os.ErrNotExist}
	}

	return r.compileDiscovered(files, load)
}

// compileDiscovered runs the shared legacy or page-scoped build for a set of
// discovered files.
func (r *Render) compileDiscovered(files []templateFile, load func(templateFile) ([]byte, error)) (*TemplateSet, error) {
	if len(r.opt.PageScopes) == 0 {
		return r.buildLegacyTemplateSet(files, load)
	}

	shared, scoped, err := r.partitionTemplates(files)
	if err != nil {
		return nil, err
	}

	return r.buildScopedTemplateSet(shared, scoped, load)
}

// templateLoader returns a function that reads one template source through the
// configured FileSystem or Asset callback.
func (r *Render) templateLoader() func(templateFile) ([]byte, error) {
	if r.opt.Asset != nil && r.opt.AssetNames != nil {
		return func(file templateFile) ([]byte, error) {
			return r.opt.Asset(file.source)
		}
	}

	return func(file templateFile) ([]byte, error) {
		return r.opt.FileSystem.ReadFile(file.source)
	}
}

// startDirectoryWatcher watches the template directory in development mode.
// When the FileSystem cannot provide any real watchable directory (for example
// an in-memory test filesystem) it returns nil so callers fall back to
// recompiling on each request instead of silently never recompiling.
func (r *Render) startDirectoryWatcher() *fsnotify.Watcher {
	watcher, err := fsnotify.NewWatcher()
	if err != nil {
		log.Printf("Unable to create new watcher for template files. "+
			"Templates will be recompiled on every render. Error: %v\n", err)

		return nil
	}

	added := 0

	_ = r.opt.FileSystem.Walk(r.opt.Directory, func(filePath string, info os.FileInfo, _ error) error {
		if info != nil && info.IsDir() && watcher.Add(filePath) == nil {
			added++
		}

		return nil
	})

	if added == 0 {
		_ = watcher.Close()

		return nil
	}

	return watcher
}

// runWatcher recompiles once after the first watcher event and closes the
// watcher, matching the single-shot recompilation behavior of the original
// implementation while keeping the new atomic generation swap.
func (r *Render) runWatcher(watcher *fsnotify.Watcher) {
	go func() {
		select {
		case _, ok := <-watcher.Events:
			if !ok {
				return
			}
		case _, ok := <-watcher.Errors:
			if !ok {
				return
			}
		}

		_ = watcher.Close()

		r.lock.RLock()
		closed := r.closed
		r.lock.RUnlock()

		if closed {
			return
		}

		if err := r.CompileTemplates(); err != nil {
			log.Printf("Template recompilation failed; continuing to use the previous template generation. Error: %v\n", err)
		}
	}()
}

// CompileTemplates builds a complete new generation of templates and publishes
// it atomically. A failed compile leaves the previously published generation
// untouched and returns a readable error instead of panicking. The error from
// the very first compile is also returned by NewWithError.
func (r *Render) CompileTemplates() error {
	r.compileLock.Lock()
	defer r.compileLock.Unlock()

	r.lock.RLock()
	if r.closed {
		r.lock.RUnlock()

		return nil
	}
	previousWatcher := r.watcher
	r.lock.RUnlock()

	// Replace (never accumulate) watchers across recompilations. The previous
	// watcher is typically already closed by the goroutine that fired it;
	// closing an already closed watcher is a harmless no-op here.
	if previousWatcher != nil {
		_ = previousWatcher.Close()
	}

	var watcher *fsnotify.Watcher
	if r.opt.IsDevelopment && r.opt.FileSystem != nil && r.opt.Asset == nil {
		watcher = r.startDirectoryWatcher()
	}

	set, err := r.compileTemplateSet()
	if err != nil {
		// Keep serving the previous generation; remember the failure so it
		// can be inspected while the system stays on the older templates.
		r.compileErr = err
		if watcher != nil {
			_ = watcher.Close()
		}

		return err
	}

	r.lock.Lock()
	r.templateSet = set
	r.watcher = watcher
	r.hasWatcher = watcher != nil
	r.lock.Unlock()

	r.compileErr = nil

	if watcher != nil {
		r.runWatcher(watcher)
	}

	return nil
}

// Close releases background resources held by the Render, currently the
// development-mode filesystem watcher. After Close, watcher events no longer
// trigger recompilation. It is safe to call multiple times.
func (r *Render) Close() error {
	r.lock.Lock()
	r.closed = true
	watcher := r.watcher
	r.watcher = nil
	r.hasWatcher = false
	r.lock.Unlock()

	if watcher != nil {
		return watcher.Close()
	}

	return nil
}

// CompileError returns the error of the most recent failed template
// compilation, or nil when the last compilation succeeded.
func (r *Render) CompileError() error {
	r.compileLock.Lock()
	defer r.compileLock.Unlock()

	return r.compileErr
}

// currentTemplateSet returns the published generation under a read lock.
func (r *Render) currentTemplateSet() *TemplateSet {
	r.lock.RLock()
	defer r.lock.RUnlock()

	return r.templateSet
}

// ensureDevelopmentGeneration triggers a recompile in development mode only
// when no filesystem watcher is available, preserving the historical
// recompile-on-every-request fallback.
func (r *Render) ensureDevelopmentGeneration() {
	r.lock.RLock()
	hasWatcher := r.hasWatcher
	r.lock.RUnlock()

	if !hasWatcher {
		_ = r.CompileTemplates()
	}
}
