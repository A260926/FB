package zerolog

import (
	"context"
	"log/slog"
	"time"
)

// SlogGroupMode selects how slog groups (WithGroup and slog.Group attributes)
// are rendered by SlogHandler.
type SlogGroupMode uint8

const (
	// SlogGroupFlatten is the default mode and keeps the historical zerolog
	// behavior: group names are joined into dotted attribute keys. For example
	// WithGroup("request") followed by an "id" attribute renders the flat key
	// "request.id". Attribute keys that themselves contain a dot are ordinary
	// keys in this mode; the dot is only ever introduced as a group separator.
	SlogGroupFlatten SlogGroupMode = iota

	// SlogGroupNested renders groups as real nested objects instead of joining
	// their names into dotted keys. WithGroup("request") followed by an "id"
	// attribute renders {"request":{"id":...}}. Groups that never receive an
	// attribute are omitted, an empty-name group opens the current object, and
	// an attribute key containing a dot (e.g. "service.name") stays a single
	// literal key instead of being split into a path.
	SlogGroupNested
)

// SlogOption customizes a SlogHandler at construction time.
type SlogOption func(*SlogHandler)

// WithSlogGroupMode selects how the handler encodes slog groups. The default
// zero value is SlogGroupFlatten.
func WithSlogGroupMode(mode SlogGroupMode) SlogOption {
	return func(h *SlogHandler) {
		h.mode = mode
	}
}

// SlogHandler implements the slog.Handler interface using a zerolog.Logger
// as the underlying log backend. This allows code that uses the standard
// library's slog package to route log output through zerolog.
type SlogHandler struct {
	logger Logger
	mode   SlogGroupMode
	// groups holds the WithGroup names currently opened, in order. Attributes
	// bound through WithAttrs remember the group path that was open at binding
	// time, so reusing a parent handler can never be polluted by a child.
	groups []string
	attrs  []slogAttr
}

type slogAttr struct {
	attr   slog.Attr
	groups []string // group path opened when the attribute was bound
}

// NewSlogHandler creates a new slog.Handler that writes log records to the
// given zerolog.Logger. The handler maps slog levels to zerolog levels and
// converts slog attributes to zerolog fields.
func NewSlogHandler(logger Logger, opts ...SlogOption) *SlogHandler {
	h := &SlogHandler{logger: logger}
	for _, opt := range opts {
		opt(h)
	}
	return h
}

// Enabled reports whether the handler handles records at the given level.
// It mirrors Logger.should's level and writer checks (without sampling).
func (h *SlogHandler) Enabled(_ context.Context, level slog.Level) bool {
	if h.logger.w == nil {
		return false
	}
	zl := slogToZerologLevel(level)
	if zl < GlobalLevel() {
		return false
	}
	return zl >= h.logger.level
}

// Handle handles the Record. It converts the slog.Record into a zerolog event
// and writes it using the underlying zerolog.Logger. Record attributes,
// including their LogValuers, are only evaluated when the record is actually
// enabled: a disabled level returns before Record.Attrs is ever called.
func (h *SlogHandler) Handle(ctx context.Context, record slog.Record) error {
	zlevel := slogToZerologLevel(record.Level)
	event := h.logger.WithLevel(zlevel)
	if event == nil {
		// Disabled level: do not touch the record, so LogValuer values carried
		// by it are never resolved for a message that is not going to be logged.
		return nil
	}

	// Propagate slog context to the zerolog event so that hooks
	// relying on Event.GetCtx() (e.g. tracing) can access it.
	if ctx != nil {
		event = event.Ctx(ctx)
	}

	if h.mode == SlogGroupNested {
		event = h.handleNested(event, record)
	} else {
		event = h.handleFlat(event, record)
	}

	// Add timestamp from the slog record, but only if the logger doesn't
	// already have a timestampHook (added via .With().Timestamp()) to
	// avoid duplicate timestamp keys in the output.
	if !record.Time.IsZero() && !h.hasTimestampHook() {
		event.Time(TimestampFieldName, record.Time)
	}

	event.Msg(record.Message)
	return nil
}

// handleFlat renders groups by joining their names into dotted attribute keys.
func (h *SlogHandler) handleFlat(event *Event, record slog.Record) *Event {
	// Pre-attached attrs from WithAttrs. Their LogValuers were already resolved
	// once, at WithAttrs time; Resolve on the resulting values is a no-op.
	for _, a := range h.attrs {
		event = appendFlatAttr(event, a.attr, slogGroupPrefix(a.groups))
	}

	// Attrs from the record itself: LogValuers are resolved now, while handling
	// this enabled record.
	recordPrefix := slogGroupPrefix(h.groups)
	record.Attrs(func(a slog.Attr) bool {
		event = appendFlatAttr(event, a, recordPrefix)
		return true
	})
	return event
}

// handleNested renders WithGroup paths as real nested objects. Group objects
// are opened lazily and only when an attribute needs them, so empty groups are
// never emitted. Values are written straight into the Event buffers and go
// through the same encoder channels as any other zerolog field, which keeps
// JSON and CBOR (binary_log build) output structurally identical.
func (h *SlogHandler) handleNested(event *Event, record slog.Record) *Event {
	nw := &nestedWriter{event: event}

	// Bound attrs are stored in binding order, and each later WithAttrs can
	// only add groups, so their group paths are non-decreasing in depth.
	for _, a := range h.attrs {
		nw.appendAttr(a.attr, a.groups)
	}

	// Record attrs all carry the handler's current, deepest group path.
	record.Attrs(func(a slog.Attr) bool {
		nw.appendAttr(a, h.groups)
		return true
	})

	nw.close(event)
	return event
}

// nestedWriter keeps the stack of group objects opened while handling one
// record. Each node is an ordinary zerolog Event dict; no intermediate
// map[string]any is built or re-serialized.
type nestedWriter struct {
	event *Event
	stack []nestedGroup
}

type nestedGroup struct {
	name string
	dict *Event
}

// target returns the Event that receives an attribute at the given group path,
// lazily creating a dict for every group not opened yet.
func (nw *nestedWriter) target(path []string) *Event {
	for len(nw.stack) < len(path) {
		name := path[len(nw.stack)]
		parent := nw.event
		if len(nw.stack) > 0 {
			parent = nw.stack[len(nw.stack)-1].dict
		}
		nw.stack = append(nw.stack, nestedGroup{name: name, dict: parent.CreateDict()})
	}
	if len(nw.stack) == 0 {
		return nw.event
	}
	return nw.stack[len(nw.stack)-1].dict
}

func (nw *nestedWriter) appendAttr(attr slog.Attr, groups []string) {
	if attr.Equal(slog.Attr{}) {
		return
	}
	// Resolve here: bound attrs were already resolved at WithAttrs time and
	// Resolve is a no-op for them, while record attrs resolve per record.
	attr.Value = attr.Value.Resolve()

	if attr.Value.Kind() == slog.KindGroup {
		children := attr.Value.Group()
		if len(children) == 0 {
			return // empty groups are omitted
		}
		if attr.Key == "" {
			// An empty-name group opens the current object: its members are
			// inlined at the current group depth.
			for _, child := range children {
				nw.appendAttr(child, groups)
			}
			return
		}
		target := nw.target(groups)
		dict := target.CreateDict()
		sub := &nestedWriter{event: dict}
		for _, child := range children {
			sub.appendAttr(child, nil)
		}
		sub.close(dict)
		target.Dict(attr.Key, dict)
		return
	}

	if attr.Key == "" {
		return
	}
	appendSlogValue(nw.target(groups), attr.Key, attr.Value)
}

// close folds the opened group dicts back into their parents, innermost first.
func (nw *nestedWriter) close(root *Event) {
	for i := len(nw.stack) - 1; i >= 1; i-- {
		nw.stack[i-1].dict.Dict(nw.stack[i].name, nw.stack[i].dict)
	}
	if len(nw.stack) > 0 {
		root.Dict(nw.stack[0].name, nw.stack[0].dict)
	}
}

// hasTimestampHook reports whether the logger has a timestampHook installed,
// which would cause duplicate timestamp fields if we also emit record.Time.
func (h *SlogHandler) hasTimestampHook() bool {
	for _, hook := range h.logger.hooks {
		if _, ok := hook.(timestampHook); ok {
			return true
		}
	}
	return false
}

// WithAttrs returns a new Handler with the given attributes pre-attached.
// These attributes will be included in every subsequent log record. Per the
// slog contract, LogValuer values are resolved once at binding time rather
// than on every handled record.
func (h *SlogHandler) WithAttrs(attrs []slog.Attr) slog.Handler {
	if len(attrs) == 0 {
		return h
	}
	h2 := h.clone()
	for _, attr := range attrs {
		if attr.Equal(slog.Attr{}) {
			continue
		}
		attr.Value = attr.Value.Resolve()
		h2.attrs = append(h2.attrs, slogAttr{attr: attr, groups: h2.groups})
	}
	return h2
}

// WithGroup returns a new Handler with the given group name. All subsequent
// attributes will be nested under this group name in the output. An empty
// name opens the current group and, as it adds no nesting state, returns the
// handler unchanged.
func (h *SlogHandler) WithGroup(name string) slog.Handler {
	if name == "" {
		return h
	}
	h2 := h.clone()
	h2.groups = append(h2.groups, name)
	return h2
}

func (h *SlogHandler) clone() *SlogHandler {
	h2 := &SlogHandler{
		logger: h.logger,
		mode:   h.mode,
	}
	if len(h.attrs) > 0 {
		h2.attrs = make([]slogAttr, len(h.attrs))
		copy(h2.attrs, h.attrs)
	}
	if len(h.groups) > 0 {
		h2.groups = append(h2.groups, h.groups...)
	}
	return h2
}

// slogToZerologLevel maps slog levels to zerolog levels.
//
// slog levels:  Debug=-4, Info=0, Warn=4, Error=8
// zerolog levels: Trace=-1, Debug=0, Info=1, Warn=2, Error=3, Fatal=4, Panic=5
func slogToZerologLevel(level slog.Level) Level {
	switch {
	case level < slog.LevelDebug:
		return TraceLevel
	case level < slog.LevelInfo:
		return DebugLevel
	case level < slog.LevelWarn:
		return InfoLevel
	case level < slog.LevelError:
		return WarnLevel
	default:
		return ErrorLevel
	}
}

// zerologToSlogLevel maps zerolog levels to slog levels.
func zerologToSlogLevel(level Level) slog.Level {
	switch level {
	case TraceLevel:
		return slog.LevelDebug - 4
	case DebugLevel:
		return slog.LevelDebug
	case InfoLevel:
		return slog.LevelInfo
	case WarnLevel:
		return slog.LevelWarn
	case ErrorLevel:
		return slog.LevelError
	case FatalLevel:
		return slog.LevelError + 4
	case PanicLevel:
		return slog.LevelError + 8
	default:
		return slog.LevelInfo
	}
}

// slogGroupPrefix renders a group path as the dotted prefix used by
// SlogGroupFlatten.
func slogGroupPrefix(groups []string) string {
	if len(groups) == 0 {
		return ""
	}
	prefix := groups[0]
	for _, name := range groups[1:] {
		prefix += "." + name
	}
	return prefix
}

// joinPrefix concatenates a prefix and key with a dot separator.
// It avoids allocations when either prefix or key is empty.
func joinPrefix(prefix, key string) string {
	if prefix == "" {
		return key
	}
	if key == "" {
		return prefix
	}
	return prefix + "." + key
}

// appendFlatAttr appends a single slog.Attr to the zerolog event in flatten
// mode, joining group names into dotted keys. Group attributes recurse with an
// extended prefix; an empty group contributes nothing.
func appendFlatAttr(event *Event, attr slog.Attr, prefix string) *Event {
	if event == nil || attr.Equal(slog.Attr{}) {
		return event
	}

	// Resolve the attribute to handle LogValuer types. Values resolved earlier
	// (WithAttrs) are no longer LogValuers, so this does not re-evaluate them.
	attr.Value = attr.Value.Resolve()

	if attr.Value.Kind() == slog.KindGroup {
		attrs := attr.Value.Group()
		if len(attrs) == 0 {
			return event
		}
		groupPrefix := joinPrefix(prefix, attr.Key)
		for _, ga := range attrs {
			event = appendFlatAttr(event, ga, groupPrefix)
		}
		return event
	}

	// Skip empty keys for non-group attributes
	if attr.Key == "" {
		return event
	}

	return appendSlogValue(event, joinPrefix(prefix, attr.Key), attr.Value)
}

// appendSlogValue writes a single resolved slog.Value under key using the
// zerolog Event's typed encoders, avoiding reflection where possible. The same
// code path backs JSON and CBOR (binary_log) output.
func appendSlogValue(event *Event, key string, val slog.Value) *Event {
	if event == nil {
		return event
	}
	switch val.Kind() {
	case slog.KindString:
		event = event.Str(key, val.String())
	case slog.KindInt64:
		event = event.Int64(key, val.Int64())
	case slog.KindUint64:
		event = event.Uint64(key, val.Uint64())
	case slog.KindFloat64:
		event = event.Float64(key, val.Float64())
	case slog.KindBool:
		event = event.Bool(key, val.Bool())
	case slog.KindDuration:
		event = event.Dur(key, val.Duration())
	case slog.KindTime:
		event = event.Time(key, val.Time())
	case slog.KindAny:
		v := val.Any()
		switch cv := v.(type) {
		case error:
			event = event.AnErr(key, cv)
		case time.Duration:
			event = event.Dur(key, cv)
		case time.Time:
			event = event.Time(key, cv)
		case []byte:
			event = event.Bytes(key, cv)
		default:
			event = event.Interface(key, v)
		}
	default:
		event = event.Interface(key, val.Any())
	}
	return event
}

// Verify at compile time that SlogHandler satisfies the slog.Handler interface.
var _ slog.Handler = (*SlogHandler)(nil)
