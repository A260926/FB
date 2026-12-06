package render

import (
	"errors"
	"fmt"
	"html/template"
	"path"
	"strings"
)

// PageScope configures one page-level template scope. When PageScopes is set,
// every scope is compiled into its own template set together with the shared
// templates, so different pages may define template blocks (e.g. "content" or
// "sidebar") using the same names without overriding each other.
type PageScope struct {
	// RelativePath is the page directory relative to Options.Directory,
	// e.g. "pages/home". Only templates inside this directory are local to
	// the scope; the same relative naming rule is used for directories,
	// embedded filesystems and Asset callbacks.
	RelativePath string
	// Entry is the page entry template name relative to the scope directory
	// and without its extension, e.g. "index". Rendering the page requests
	// this name (joined with the scope path, e.g. "pages/home/index").
	Entry string
}

// ErrTemplateCompile wraps a failure while compiling a single template source.
// It implements Unwrap so errors.Is/As keep working with the underlying
// html/template error.
type ErrTemplateCompile struct {
	// Source identifies the template file (relative template name or asset
	// name) that failed to compile.
	Source string
	// Err is the underlying compilation error.
	Err error
}

// Error implements the error interface.
func (e *ErrTemplateCompile) Error() string {
	if e.Source == "" {
		return e.Err.Error()
	}

	return fmt.Sprintf("template %s: %v", e.Source, e.Err)
}

// Unwrap returns the wrapped compilation error.
func (e *ErrTemplateCompile) Unwrap() error {
	return e.Err
}

var (
	// ErrNoTemplatesAvailable is returned by HTML when a compilation has never
	// produced a usable template set (for example the first startup compile
	// failed) instead of panicking or writing an empty 200 response.
	ErrNoTemplatesAvailable = errors.New("render: no templates are available")
	// errTemplateNotFound is formatted lazily to preserve the historical
	// html/template error wording for an undefined template.
	errTemplateNotFound = errors.New("html/template")
)

// TemplateSet is one fully compiled generation of templates. In scoped mode it
// holds one independent template tree per page scope plus the shared templates;
// in legacy mode it holds a single tree. Instances are treated as immutable
// once published, so in-flight requests keep using a consistent generation even
// while a newer one is being compiled.
type TemplateSet struct {
	// root is the single shared tree used when page scopes are disabled.
	root *template.Template
	// shared is the shared-only tree in scoped mode; page trees are clones
	// of it.
	shared *template.Template
	// scoped reports whether page-scope compilation was enabled.
	scoped bool
	// pages maps the entry template name (relative to Options.Directory,
	// slash separated and without extension) to that page's own tree.
	pages map[string]*template.Template
	// scopeOf maps every local template name of a scope back to its entry
	// name, so local partials resolve inside the page they belong to.
	scopeOf map[string]string
}

// Lookup returns the template tree that owns the given name, or nil if no
// published template set contains it.
func (s *TemplateSet) Lookup(name string) *template.Template {
	if s == nil {
		return nil
	}

	if !s.scoped {
		if s.root.Lookup(name) == nil {
			return nil
		}

		return s.root
	}

	if entry, ok := s.scopeOf[name]; ok {
		return s.pages[entry]
	}

	// Shared templates live in the shared tree and in every cloned page tree.
	if s.shared != nil && s.shared.Lookup(name) != nil {
		return s.shared
	}

	return nil
}

// templateFile is one template source discovered through a directory, an
// embedded/io filesystem or an Asset callback.
type templateFile struct {
	// name is the template name relative to Options.Directory, slash
	// separated and without the extension, e.g. "pages/home/index".
	name string
	// source is the identifier handed back to ReadFile/Asset, or the asset
	// path itself. It is only used for loading and error messages.
	source string
}

// normalizeScopeName converts a configured path or entry name into the slash
// separated form used internally for every template source.
func normalizeScopeName(name string) string {
	name = strings.TrimSpace(name)
	name = strings.ReplaceAll(name, "\\", "/")
	name = strings.TrimPrefix(name, "./")
	name = strings.TrimPrefix(name, "/")

	return path.Clean(name)
}

// templateNameFromRel strips a matching extension and converts a relative file
// path into its template name. It mirrors the historical directory walker and
// asset loader naming rules for all three sources.
func templateNameFromRel(rel string, extensions []string) (string, bool) {
	rel = strings.ReplaceAll(rel, "\\", "/")

	ext := ""
	if strings.Contains(rel, ".") {
		ext = path.Ext(rel)
	}

	for _, extension := range extensions {
		if ext == extension {
			return rel[:len(rel)-len(ext)], true
		}
	}

	return "", false
}

// newTemplateRoot creates a template tree configured with the render options.
func (r *Render) newTemplateRoot() *template.Template {
	root := template.New(r.opt.Directory)

	if len(r.opt.HTMLTemplateOption) > 0 {
		root.Option(r.opt.HTMLTemplateOption)
	}

	root.Delims(r.opt.Delims.Left, r.opt.Delims.Right)

	for _, funcs := range r.opt.Funcs {
		root.Funcs(funcs)
	}

	root.Funcs(helperFuncs())

	return root
}

// parseOne parses a single template source in an isolated tree so that the
// names it defines can be validated before it is merged into a page tree.
func (r *Render) parseOne(file templateFile, content []byte) (*template.Template, error) {
	isolated := r.newTemplateRoot()
	tmpl := isolated.New(file.name)

	if _, err := tmpl.Parse(string(content)); err != nil {
		return nil, &ErrTemplateCompile{Source: file.name, Err: err}
	}

	return isolated, nil
}

// definedNames returns the template names introduced by an isolated parse:
// the file's own template name plus every {{define}} block it contains. The
// isolated tree's root name is excluded because it is only the
// Options.Directory placeholder and would otherwise appear for every file.
func definedNames(isolated *template.Template) []string {
	rootName := isolated.Name()
	templates := isolated.Templates()
	names := make([]string, 0, len(templates))

	for _, tmpl := range templates {
		if tmpl.Name() == rootName {
			continue
		}

		names = append(names, tmpl.Name())
	}

	return names
}

// mergeParsed parses one source into the target tree. When seen is non-nil
// (page-scope mode) every occupied namespace entry — file names and define
// blocks share one namespace in html/template — is checked and cross-file
// duplicates are rejected instead of silently overriding the earlier parse.
// A nil seen keeps the historical legacy behavior, where a later parse
// overrides an earlier one exactly like html/template's default semantics.
func (r *Render) mergeParsed(target *template.Template, file templateFile, content []byte, seen map[string]string) error {
	if seen == nil {
		tmpl := target.New(file.name)
		if _, err := tmpl.Parse(string(content)); err != nil {
			return &ErrTemplateCompile{Source: file.name, Err: err}
		}

		return nil
	}

	isolated, err := r.parseOne(file, content)
	if err != nil {
		return err
	}

	for _, name := range definedNames(isolated) {
		// A second define with the same name inside one file overrides the
		// first one, matching html/template's own behavior. Only another file
		// claiming the same namespace entry is a collision.
		if previous, ok := seen[name]; ok && previous != file.name {
			return &ErrTemplateCompile{
				Source: file.name,
				Err:    fmt.Errorf("duplicate template definition %q already defined in %q", name, previous),
			}
		}
	}

	for _, name := range definedNames(isolated) {
		seen[name] = file.name
	}

	tmpl := target.New(file.name)
	if _, err := tmpl.Parse(string(content)); err != nil {
		return &ErrTemplateCompile{Source: file.name, Err: err}
	}

	return nil
}

// buildLegacyTemplateSet keeps the pre-scope behavior: every discovered
// template is parsed into one shared tree with html/template's default
// (last-write-wins) semantics, including for duplicate definitions.
func (r *Render) buildLegacyTemplateSet(files []templateFile, load func(templateFile) ([]byte, error)) (*TemplateSet, error) {
	root := r.newTemplateRoot()

	for _, file := range files {
		content, err := load(file)
		if err != nil {
			return nil, &ErrTemplateCompile{Source: file.name, Err: err}
		}

		if err := r.mergeParsed(root, file, content, nil); err != nil {
			return nil, err
		}
	}

	return &TemplateSet{root: root, scoped: false}, nil
}

// buildScopedTemplateSet compiles one independent tree per page scope. Each
// tree starts from the shared templates and only receives the local templates
// of its own scope, so same-named define blocks across pages never collide.
func (r *Render) buildScopedTemplateSet(shared []templateFile, scopes map[string][]templateFile, load func(templateFile) ([]byte, error)) (*TemplateSet, error) {
	sharedRoot := r.newTemplateRoot()
	sharedSeen := make(map[string]string, len(shared))

	for _, file := range shared {
		content, err := load(file)
		if err != nil {
			return nil, &ErrTemplateCompile{Source: file.name, Err: err}
		}

		if err := r.mergeParsed(sharedRoot, file, content, sharedSeen); err != nil {
			return nil, err
		}
	}

	set := &TemplateSet{
		scoped:  true,
		shared:  sharedRoot,
		pages:   make(map[string]*template.Template, len(scopes)),
		scopeOf: make(map[string]string),
	}

	for _, scope := range r.opt.PageScopes {
		scopePath := normalizeScopeName(scope.RelativePath)
		entry := normalizeScopeName(scope.Entry)
		entryName := path.Join(scopePath, entry)

		localFiles, ok := scopes[scopePath]
		if !ok {
			return nil, &ErrTemplateCompile{
				Source: scopePath,
				Err:    fmt.Errorf("page scope directory %q contains no templates", scopePath),
			}
		}

		// Clone the shared generation: the clone keeps every shared template
		// while parse results added afterwards stay local to this page.
		pageRoot, err := sharedRoot.Clone()
		if err != nil {
			return nil, &ErrTemplateCompile{Source: scopePath, Err: err}
		}

		// Duplicate detection is per tree. Pages are compiled into separate
		// trees, so same-named define blocks across pages never collide by
		// construction; within one page two local files claiming the same
		// name is still an error. A page is allowed to override a shared
		// {{block}} definition — that is html/template's intended layout
		// override mechanism and only affects this page's clone.
		seen := make(map[string]string, len(localFiles))

		entryFound := false

		for _, file := range localFiles {
			content, loadErr := load(file)
			if loadErr != nil {
				return nil, &ErrTemplateCompile{Source: file.name, Err: loadErr}
			}

			if mergeErr := r.mergeParsed(pageRoot, file, content, seen); mergeErr != nil {
				return nil, mergeErr
			}

			if file.name == entryName {
				entryFound = true
			}

			set.scopeOf[file.name] = entryName
		}

		if !entryFound {
			return nil, &ErrTemplateCompile{
				Source: scopePath,
				Err:    fmt.Errorf("page scope %q is missing its entry template %q", scopePath, entryName),
			}
		}

		if layout := r.opt.Layout; layout != "" && pageRoot.Lookup(layout) == nil {
			return nil, &ErrTemplateCompile{
				Source: entryName,
				Err:    fmt.Errorf("page scope %q references missing layout %q", scopePath, layout),
			}
		}

		set.pages[entryName] = pageRoot
	}

	return set, nil
}

// undefinedTemplateError preserves the error wording historically produced by
// html/template when ExecuteTemplate cannot find a template.
func undefinedTemplateError(name string) error {
	return fmt.Errorf("%w: %q is undefined", errTemplateNotFound, name)
}
