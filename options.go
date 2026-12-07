package koanf

// options contains options to modify the behavior of Koanf.Load.
type options struct {
	merge func(a, b map[string]any) error

	// source is the provenance name recorded for the write performed by a
	// Load (or an internal write such as Set). It is only used when origin
	// tracking is enabled on the Koanf instance.
	source string
}

// newOptions creates a new options instance.
func newOptions(opts []Option) *options {
	o := new(options)
	o.apply(opts)
	return o
}

// Option is a generic type used to modify the behavior of Koanf.Load.
type Option func(*options)

// apply the given options.
func (o *options) apply(opts []Option) {
	for _, opt := range opts {
		opt(o)
	}
}

// WithMergeFunc is an option to modify the merge behavior of Koanf.Load.
// If unset, the default merge function is used.
//
// The merge function is expected to merge map src into dest (left to right).
//
// When origin tracking (Conf.TrackOrigins) is enabled, a custom merge
// function cannot be attributed leaf by leaf, so Load returns
// ErrUntraceableMerge before the callback is invoked. Untracked instances
// keep the original callback behavior.
func WithMergeFunc(merge func(src, dest map[string]any) error) Option {
	return func(o *options) {
		o.merge = merge
	}
}

// WithSource names the origin source of a Load write, for example a file
// name, a provider name or an environment layer. When the name is empty
// (or the option is not given), writes are recorded under the default
// source name "<load>".
//
// WithSource has no effect on instances created without
// Conf.TrackOrigins.
func WithSource(name string) Option {
	return func(o *options) {
		o.source = name
	}
}
