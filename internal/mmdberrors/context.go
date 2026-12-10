package mmdberrors

import (
	"fmt"
	"strconv"
	"strings"
)

// ContextualError provides detailed error context with offset and path information.
// This is only allocated when an error actually occurs, ensuring zero allocation
// on the happy path.
type ContextualError struct {
	Err    error
	Path   string
	Offset uint
}

func (e ContextualError) Error() string {
	if e.Path != "" {
		return fmt.Sprintf("at offset %d, path %s: %v", e.Offset, e.Path, e.Err)
	}
	return fmt.Sprintf("at offset %d: %v", e.Offset, e.Err)
}

func (e ContextualError) Unwrap() error {
	return e.Err
}

// ErrorContextTracker is an optional interface that can be used to track
// path context for better error messages. Only used when explicitly enabled
// and only allocates when an error occurs.
type ErrorContextTracker interface {
	// BuildPath constructs a path string for the current decoder state.
	// This is only called when an error occurs, so allocation is acceptable.
	BuildPath() string
}

// WrapWithContext wraps an error with offset and optional path context.
// This function is designed to have zero allocation on the happy path -
// it only allocates when an error actually occurs.
func WrapWithContext(err error, offset uint, tracker ErrorContextTracker) error {
	if err == nil {
		return nil // Zero allocation - no error to wrap
	}

	// Only allocate when we actually have an error
	ctxErr := ContextualError{
		Offset: offset,
		Err:    err,
	}

	// Only build path if tracker is provided (opt-in behavior)
	if tracker != nil {
		ctxErr.Path = tracker.BuildPath()
	}

	return ctxErr
}

// PathBuilder helps build JSON-pointer-like paths efficiently.
// Only used when an error occurs, so allocations are acceptable here.
type PathBuilder struct {
	segments []string
}

// NewPathBuilder creates a new path builder.
func NewPathBuilder() *PathBuilder {
	return &PathBuilder{
		segments: make([]string, 0, 8), // Pre-allocate for common depth
	}
}

// BuildPath implements ErrorContextTracker interface.
func (p *PathBuilder) BuildPath() string {
	return p.Build()
}

// PrependMap adds a map key to the beginning of the path (for retroactive building).
func (p *PathBuilder) PrependMap(key string) {
	p.segments = append([]string{key}, p.segments...)
}

// PrependSlice adds a slice index to the beginning of the path (for retroactive building).
func (p *PathBuilder) PrependSlice(index int) {
	p.segments = append([]string{strconv.Itoa(index)}, p.segments...)
}

// Build constructs the full path string.
func (p *PathBuilder) Build() string {
	if len(p.segments) == 0 {
		return "/"
	}
	return "/" + strings.Join(p.segments, "/")
}

// maxPathLength bounds a rendered error path. A corrupt database can nest
// hundreds of levels; building an ever-growing path on every unwind frame
// is quadratic in the nesting depth and can itself allocate several MiB.
// Paths are truncated at this length while retaining the outermost segments,
// which identify the top-level field the caller requested.
const maxPathLength = 1024

// FixedPath is an ErrorContextTracker that renders a prebuilt path string.
type FixedPath string

// BuildPath implements ErrorContextTracker.
func (p FixedPath) BuildPath() string { return string(p) }

// PrependPath prepends one new outer segment (a raw map key or decimal slice
// index, without a leading slash) to an existing rendered path that starts
// with "/". The result is bounded to maxPathLength bytes; when truncated,
// the leading (outermost) segments are kept and a marker is appended.
func PrependPath(existing, segment string) string {
	combined := "/" + segment + existing
	if len(combined) <= maxPathLength {
		return combined
	}

	cut := maxPathLength
	// Prefer a boundary between segments so the retained prefix ends with a
	// complete segment.
	for cut > 1 && combined[cut-1] != '/' {
		cut--
	}
	if cut <= 1 {
		cut = maxPathLength
	}
	return combined[:cut] + "/...(truncated)"
}

// ParseAndExtend parses an existing path and extends this builder with those segments.
// This is used for retroactive path building during error unwinding.
func (p *PathBuilder) ParseAndExtend(path string) {
	if path == "" || path == "/" {
		return
	}

	// Remove leading slash and split
	if path[0] == '/' {
		path = path[1:]
	}

	segments := strings.SplitSeq(path, "/")
	for segment := range segments {
		if segment != "" {
			p.segments = append(p.segments, segment)
		}
	}
}
