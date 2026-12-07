package zerolog

import "log/slog"

// SlogGroupMode selects how the SlogHandler encodes slog groups
// (both the groups opened with Handler.WithGroup and the inline groups
// created with slog.Group).
type SlogGroupMode int

const (
	// SlogGroupDot is the default, backward-compatible mode: group paths
	// are flattened into dot-joined keys. For example
	// WithGroup("request") followed by attr "id" is emitted as the flat
	// key "request.id". Attribute keys that already contain dots are
	// joined as-is and are never interpreted as paths.
	SlogGroupDot SlogGroupMode = iota

	// SlogGroupNested encodes groups as real nested objects through the
	// normal Event/encoder channel (JSON objects or CBOR maps depending
	// on the build). For example WithGroup("request") followed by attr
	// "id" is emitted as {"request":{"id":...}} (JSON) or the equivalent
	// CBOR map. Group and attribute names are used verbatim: an
	// attribute key such as "trace.id" remains a single literal key
	// inside the group object and is not split on dots.
	SlogGroupNested
)

// SlogHandlerOption configures a SlogHandler created with NewSlogHandler.
type SlogHandlerOption func(*SlogHandler)

// SlogHandlerOptions is the struct form of SlogHandler configuration.
// It is convenient when options are assembled by application code.
type SlogHandlerOptions struct {
	// GroupMode selects the group encoding. The zero value is
	// SlogGroupDot (the historical dot-joined behavior).
	GroupMode SlogGroupMode

	// StructuredGroups, when true, is a shorthand for GroupMode ==
	// SlogGroupNested. If both are set, StructuredGroups wins.
	StructuredGroups bool
}

// apply applies the options to h.
func (o SlogHandlerOptions) apply(h *SlogHandler) {
	if o.StructuredGroups || o.GroupMode == SlogGroupNested {
		h.groupMode = SlogGroupNested
	} else {
		h.groupMode = o.GroupMode
	}
}

// WithSlogGroupMode returns a SlogHandlerOption that sets the group
// encoding mode.
func WithSlogGroupMode(mode SlogGroupMode) SlogHandlerOption {
	return func(h *SlogHandler) {
		h.groupMode = mode
	}
}

// SlogStructuredGroups returns a SlogHandlerOption that enables
// SlogGroupNested mode: WithGroup and slog.Group values are rendered as
// genuine nested JSON/CBOR objects instead of dot-joined flat keys.
func SlogStructuredGroups() SlogHandlerOption {
	return WithSlogGroupMode(SlogGroupNested)
}

// WithSlogStructuredGroups is an alias for SlogStructuredGroups using the
// common "With" option naming convention.
func WithSlogStructuredGroups() SlogHandlerOption {
	return SlogStructuredGroups()
}

// NewSlogHandlerWithOptions creates a SlogHandler with the given
// configuration. It is equivalent to NewSlogHandler(logger, opts.apply).
func NewSlogHandlerWithOptions(logger Logger, opts SlogHandlerOptions) *SlogHandler {
	return NewSlogHandler(logger, opts.apply)
}

// NewStructuredSlogHandler creates a SlogHandler in SlogGroupNested mode.
// All groups opened with WithGroup (and inline slog.Group attributes)
// are encoded as real nested objects for both the JSON and binary_log
// (CBOR) builds.
func NewStructuredSlogHandler(logger Logger) *SlogHandler {
	return NewSlogHandler(logger, SlogStructuredGroups())
}

// WithStructuredGroups returns a derived SlogHandler that encodes groups
// as nested objects. The receiver is left unchanged; the returned handler
// shares the underlying logger and the already-bound attributes.
//
// This is a convenience for callers that constructed the default handler
// first. Prefer passing SlogStructuredGroups to NewSlogHandler when the
// mode is known up front.
func (h *SlogHandler) WithStructuredGroups() *SlogHandler {
	h2 := h.clone()
	h2.groupMode = SlogGroupNested
	return h2
}

// appendSlogAttrsNested renders the bound attributes and record attributes
// of a record using nested group objects.
//
// The whole tree is built from zerolog Event dictionaries (CreateDict and
// Event.Dict), so the active encoder emits real JSON objects or CBOR maps
// — there is no map[string]any round-trip or string patching.
func (h *SlogHandler) appendSlogAttrsNested(event *Event, record slog.Record) {
	root := newSlogNestedBuilder(event)

	// Attributes bound via WithAttrs carry the group path that was active
	// when they were bound (see slogAttr.groupPath), matching the slog
	// contract that attributes attached before a WithGroup stay outside
	// the later group.
	for _, a := range h.attrs {
		target := root.ensurePath(a.groupPath)
		target.writeAttr(a.attr)
	}

	// Record attributes all share the handler's current group stack.
	record.Attrs(func(a slog.Attr) bool {
		target := root.ensurePath(h.groupPath)
		target.writeAttr(a)
		return true
	})

	root.render()
}

// slogNestedBuilder is a node in the nested group tree. The root node
// wraps the record's own Event; every other node owns a dictionary Event
// (created via Event.CreateDict) that receives its scalar fields and is
// attached to its parent with Event.Dict once fully populated.
type slogNestedBuilder struct {
	// ev receives scalar fields. For the root node it is the record
	// Event; for group nodes it is a fresh dictionary Event.
	ev *Event

	// keys/kids are the child group objects in first-seen order.
	// Duplicate keys are kept as separate children so repeated group
	// names follow slog/zerolog's no-deduplication semantics.
	keys []string
	kids []*slogNestedBuilder

	// pathKids indexes children by literal key for reuse while routing
	// the linear WithGroup stack of a single handler scope.
	pathKids map[string]*slogNestedBuilder

	// hasScalar reports whether at least one scalar field was written.
	hasScalar bool
}

func newSlogNestedBuilder(event *Event) *slogNestedBuilder {
	return &slogNestedBuilder{
		ev:       event,
		pathKids: make(map[string]*slogNestedBuilder),
	}
}

// newChild creates a dictionary child under b. The key is used verbatim
// (dots are never interpreted as path separators).
func (b *slogNestedBuilder) newChild(key string, indexed bool) *slogNestedBuilder {
	child := &slogNestedBuilder{
		ev:       b.ev.CreateDict(),
		pathKids: make(map[string]*slogNestedBuilder),
	}
	b.keys = append(b.keys, key)
	b.kids = append(b.kids, child)
	if indexed {
		b.pathKids[key] = child
	}
	return child
}

// ensurePath walks (and lazily creates) the group chain described by
// path, reusing a single node per path segment within this builder.
func (b *slogNestedBuilder) ensurePath(path []string) *slogNestedBuilder {
	cur := b
	for _, name := range path {
		if child, ok := cur.pathKids[name]; ok {
			cur = child
			continue
		}
		cur = cur.newChild(name, true)
	}
	return cur
}

// writeAttr writes one slog.Attr into b, resolving LogValuer values at
// Handle time for record attributes (bound attributes were already
// resolved when WithAttrs was called).
func (b *slogNestedBuilder) writeAttr(attr slog.Attr) {
	// Resolve any LogValuer chain. This is a no-op for already-resolved
	// (bound) attributes and concrete values.
	attr.Value = attr.Value.Resolve()

	if attr.Value.Kind() == slog.KindGroup {
		groupAttrs := attr.Value.Group()
		if len(groupAttrs) == 0 {
			// Empty groups are omitted.
			return
		}
		if attr.Key == "" {
			// An empty-name group is expanded into the current object.
			for _, ga := range groupAttrs {
				b.writeAttr(ga)
			}
			return
		}
		child := b.newChild(attr.Key, false)
		for _, ga := range groupAttrs {
			child.writeAttr(ga)
		}
		return
	}

	// Skip empty keys for scalar attributes, matching the dot mode.
	if attr.Key == "" {
		return
	}

	b.ev = appendSlogValue(b.ev, attr.Key, attr.Value)
	b.hasScalar = true
}

// empty reports whether the node carries no scalar field and no
// non-empty child group.
func (b *slogNestedBuilder) empty() bool {
	if b.hasScalar {
		return false
	}
	for _, child := range b.kids {
		if !child.empty() {
			return false
		}
	}
	return true
}

// render attaches the node's children into b.ev (for the root) or, when
// called on a group node via renderInto, attaches b itself to parent.
func (b *slogNestedBuilder) render() {
	for i, child := range b.kids {
		child.renderInto(b.ev, b.keys[i])
	}
}

// renderInto finalizes the node's subtree and attaches it to parent under
// key. Empty group nodes are discarded instead of emitted as {}.
func (b *slogNestedBuilder) renderInto(parent *Event, key string) {
	b.render()
	if b.empty() {
		// The dictionary Event was borrowed from the pool via
		// CreateDict; return it without attaching.
		putEvent(b.ev)
		return
	}
	parent.Dict(key, b.ev)
}
