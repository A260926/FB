package gotestrunner

// FuzzEvent is one filtered output line of an admitted attempt, delivered to
// a session's sink: the same payload the batch path prints to the console,
// without the "[<Func>] " label or the final newline, and with the
// continuation marker of a force-flushed overlong line kept. Sequence
// numbers the attempt's events from 1 across both streams, in delivery
// order; per-stream order is preserved.
type FuzzEvent struct {
	Attempt  FuzzAttempt
	Stream   string // fuzzStreamStdout or fuzzStreamStderr
	Text     string
	Sequence uint64
}

// The stream names of FuzzEvent.Stream.
const (
	fuzzStreamStdout = "stdout"
	fuzzStreamStderr = "stderr"
)

// eventWriter builds the lineWriter of one stream of t: the shared
// splitting, capping and engine-line parsing of the batch path, delivering
// each line as an event of t instead of printing it. Delivery happens under
// the controller's sinkMu, which serializes the sink across all attempts; a
// revoked or sink-less task's lines are drained without being delivered,
// while its own metrics keep parsing into its own outcome.
func (c *FuzzController) eventWriter(t *fuzzTask, stream string) *lineWriter {
	w := &lineWriter{label: t.target.Func, mu: &c.sinkMu}
	w.deliver = func(payload []byte, continued bool) {
		if c.sink == nil || t.revoked.Load() {
			return
		}
		text := string(payload)
		if continued {
			text = "(line continued) " + text
		}
		t.seq++
		c.sink(FuzzEvent{Attempt: t.id, Stream: stream, Text: text, Sequence: t.seq})
	}
	return w
}

// revokeOutput invalidates t's live output and returns once no sink callback
// for t is in flight or can start again: the revoked flag is checked under
// sinkMu, so taking it once waits out any delivery already in progress.
// Events delivered before invalidation remain valid and are not retracted.
func (c *FuzzController) revokeOutput(t *fuzzTask) {
	t.revoked.Store(true)
	c.sinkMu.Lock()
	c.sinkMu.Unlock()
}
