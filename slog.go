package zerolog

import (
	"context"
	"log/slog"
	"time"
)

// SlogHandler implements the slog.Handler interface using a zerolog.Logger
// as the underlying log backend. This allows code that uses the standard
// library's slog package to route log output through zerolog.
type SlogHandler struct {
	logger    Logger
	prefix    string        // dot-joined group prefix for SlogGroupDot mode
	groupPath []string      // group name stack for SlogGroupNested mode
	groupMode SlogGroupMode // group encoding mode (defaults to SlogGroupDot)
	attrs     []slogAttr
}

type slogAttr struct {
	attr      slog.Attr
	prefix    string   // captured dot prefix at binding time (dot mode)
	groupPath []string // captured group path at binding time (nested mode)
}

// NewSlogHandler creates a new slog.Handler that writes log records to the
// given zerolog.Logger. The handler maps slog levels to zerolog levels and
// converts slog attributes to zerolog fields.
//
// By default groups are flattened into dot-joined keys (the historical
// behavior). Pass SlogStructuredGroups (or another SlogHandlerOption) to
// encode WithGroup/slog.Group values as real nested objects in both the
// JSON and binary_log (CBOR) builds.
func NewSlogHandler(logger Logger, opts ...SlogHandlerOption) *SlogHandler {
	h := &SlogHandler{logger: logger, groupMode: SlogGroupDot}
	for _, opt := range opts {
		if opt != nil {
			opt(h)
		}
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
// and writes it using the underlying zerolog.Logger.
func (h *SlogHandler) Handle(ctx context.Context, record slog.Record) error {
	zlevel := slogToZerologLevel(record.Level)
	event := h.logger.WithLevel(zlevel)
	if event == nil {
		return nil
	}

	// Propagate slog context to the zerolog event so that hooks
	// relying on Event.GetCtx() (e.g. tracing) can access it.
	if ctx != nil {
		event = event.Ctx(ctx)
	}

	// Resolve and emit attributes. The level gate above (WithLevel
	// returning nil for disabled/filtered levels) guarantees that a
	// disabled record never reaches attribute processing, so its
	// LogValuer values are not evaluated.
	if h.groupMode == SlogGroupNested {
		h.appendSlogAttrsNested(event, record)
	} else {
		// Add pre-attached attrs from WithAttrs (already resolved at
		// binding time) with the prefix captured when they were bound.
		for _, a := range h.attrs {
			event = appendSlogAttr(event, a.attr, a.prefix)
		}

		// Add attrs from the record itself; their LogValuer values are
		// resolved here, at Handle time.
		record.Attrs(func(a slog.Attr) bool {
			event = appendSlogAttr(event, a, h.prefix)
			return true
		})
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
// These attributes will be included in every subsequent log record.
//
// Per the slog contract, LogValuer values among the bound attributes are
// resolved once, at binding time (including LogValuers nested inside
// group values). The resolved form is reused by every record handled by
// the returned handler; only attributes carried by each Record are
// resolved when Handle runs.
func (h *SlogHandler) WithAttrs(attrs []slog.Attr) slog.Handler {
	if len(attrs) == 0 {
		return h
	}
	h2 := h.clone()
	for _, attr := range attrs {
		attr = resolveSlogAttrDeep(attr)
		h2.attrs = append(h2.attrs, slogAttr{
			attr:      attr,
			prefix:    h.prefix,
			groupPath: cloneStringSlice(h.groupPath),
		})
	}
	return h2
}

// WithGroup returns a new Handler with the given group name. All subsequent
// attributes will be nested under this group name in the output.
//
// In SlogGroupDot mode the group path is encoded as dot-joined keys (the
// historical behavior). In SlogGroupNested mode it becomes a real nested
// object. An empty name is a no-op and returns the receiver, matching the
// slog Handler contract.
func (h *SlogHandler) WithGroup(name string) slog.Handler {
	if name == "" {
		return h
	}
	h2 := h.clone()
	h2.groupPath = appendString(h2.groupPath, name)
	if h2.prefix != "" {
		h2.prefix = h2.prefix + "." + name
	} else {
		h2.prefix = name
	}
	return h2
}

func (h *SlogHandler) clone() *SlogHandler {
	h2 := &SlogHandler{
		logger:    h.logger,
		prefix:    h.prefix,
		groupMode: h.groupMode,
		groupPath: cloneStringSlice(h.groupPath),
	}
	if len(h.attrs) > 0 {
		h2.attrs = make([]slogAttr, len(h.attrs))
		copy(h2.attrs, h.attrs)
	}
	return h2
}

// cloneStringSlice returns an independent copy of s (nil stays nil).
func cloneStringSlice(s []string) []string {
	if len(s) == 0 {
		return nil
	}
	out := make([]string, len(s))
	copy(out, s)
	return out
}

// appendString returns a new slice with v appended to s without
// aliasing the backing array of s.
func appendString(s []string, v string) []string {
	out := make([]string, len(s)+1)
	copy(out, s)
	out[len(s)] = v
	return out
}

// resolveSlogAttrDeep resolves any LogValuer chain in attr and, for group
// values, recursively resolves the group's child attributes. It is used
// when attributes are bound via WithAttrs so that evaluation happens at
// binding time.
func resolveSlogAttrDeep(attr slog.Attr) slog.Attr {
	attr.Value = attr.Value.Resolve()
	if attr.Value.Kind() == slog.KindGroup {
		groupAttrs := attr.Value.Group()
		resolved := make([]slog.Attr, len(groupAttrs))
		for i, ga := range groupAttrs {
			resolved[i] = resolveSlogAttrDeep(ga)
		}
		attr.Value = slog.GroupValue(resolved...)
	}
	return attr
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

// appendSlogAttr appends a single slog.Attr to the zerolog event, handling
// type-specific encoding to avoid reflection where possible.
func appendSlogAttr(event *Event, attr slog.Attr, prefix string) *Event {
	if event == nil {
		return event
	}

	// Resolve the attribute to handle LogValuer types.
	// This handles slog.KindLogValuer implicitly by unwrapping
	// any values that implement slog.LogValuer to their resolved form.
	attr.Value = attr.Value.Resolve()

	// For group kinds, handle grouping before key concatenation
	if attr.Value.Kind() == slog.KindGroup {
		attrs := attr.Value.Group()
		if len(attrs) == 0 {
			return event
		}
		groupPrefix := joinPrefix(prefix, attr.Key)
		for _, ga := range attrs {
			event = appendSlogAttr(event, ga, groupPrefix)
		}
		return event
	}

	// Skip empty keys for non-group attributes
	if attr.Key == "" {
		return event
	}

	return appendSlogValue(event, joinPrefix(prefix, attr.Key), attr.Value)
}

// appendSlogValue appends a resolved slog.Value under key to the event,
// handling type-specific encoding to avoid reflection where possible.
// It is shared by the dot-joined and nested-group paths so both encoders
// (JSON and CBOR) receive identical typed fields.
func appendSlogValue(event *Event, key string, val slog.Value) *Event {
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
