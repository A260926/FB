package gotestrunner

// This file holds the output half of the fuzzing runner: line splitting,
// the engine's line filtering, and the two sinks built on them. RunFuzzTargets
// still writes "[<Func>] " prefixed lines to the console through lineWriter;
// the keyed FuzzController turns the very same filtered payloads into
// FuzzEvents.

import (
	"bytes"
	"fmt"
	"io"
	"regexp"
	"strconv"
	"sync"
)

// fuzzProgressRe matches the engine's periodic progress line, e.g.
// "fuzz: elapsed: 10s, execs: 1407280 (131111/sec), new interesting: 1 (total: 77)".
var fuzzProgressRe = regexp.MustCompile(`^fuzz: elapsed: .*execs: (\d+) .*new interesting: (\d+)`)

// lineFilter is the engine-line state shared by both sinks. It is not safe
// for concurrent use: one filter belongs to one output stream, which one
// reader feeds in order.
type lineFilter struct {
	skipNext     bool         // the line after "To re-run:" is the engine's go test command
	afterFail    bool         // the previous line was the target's own "--- FAIL:"
	deadlineFail bool         // that failure's only message was "context deadline exceeded"
	progress     FuzzProgress // from the latest "fuzz: elapsed: ..." line seen
}

// accept interprets one filtered line and returns the payload a sink should
// carry, without the console label and without the final newline. A
// continued chunk is a deliberate split of a line past the buffering cap and
// keeps the existing marker; an advice line the engine prints is dropped.
func (f *lineFilter) accept(line []byte, continued bool, label string) (text string, emit bool) {
	if continued {
		return "(line continued) " + string(line), true
	}
	trimmed := bytes.TrimSpace(line)
	if f.skipNext {
		f.skipNext = false
		if bytes.HasPrefix(trimmed, []byte("go test -run=")) {
			return "", false
		}
	}
	if bytes.Equal(trimmed, []byte("To re-run:")) {
		f.skipNext = true
		return "", false
	}
	if f.afterFail {
		f.afterFail = false
		f.deadlineFail = bytes.Equal(trimmed, []byte("context deadline exceeded"))
	} else if bytes.HasPrefix(trimmed, []byte("--- FAIL: "+label+" (")) {
		f.afterFail = true
	}
	if m := fuzzProgressRe.FindSubmatch(trimmed); m != nil {
		execs, _ := strconv.ParseInt(string(m[1]), 10, 64)
		interesting, _ := strconv.Atoi(string(m[2]))
		f.progress = FuzzProgress{Execs: execs, Interesting: interesting}
	}
	return string(line), true
}

// splitLines feeds every complete line in p to emit and holds the trailing,
// not-yet-terminated line in *buf. A buffered remainder past the cap is
// force-flushed in capped, marked chunks rather than buffered without bound.
func splitLines(p []byte, buf *[]byte, emit func(line []byte, continued bool)) {
	*buf = append(*buf, p...)

	for {
		i := bytes.IndexByte(*buf, '\n')
		if i < 0 {
			break
		}
		emit((*buf)[:i], false)
		*buf = (*buf)[i+1:]
	}

	for len(*buf) > lineWriterMaxBuf {
		emit((*buf)[:lineWriterMaxBuf], true)
		*buf = (*buf)[lineWriterMaxBuf:]
	}
}

// flushPartial flushes the remainder of a stream once its writer is closed.
func flushPartial(buf *[]byte, emit func(line []byte, continued bool)) {
	if len(*buf) > 0 {
		line := *buf
		*buf = nil
		emit(line, false)
	}
}

// fuzzStreamWriter is one output stream of a fuzz process: a writer the
// process manager feeds, plus the engine state the outcome interpretation
// reads once the stream has drained.
type fuzzStreamWriter interface {
	io.WriteCloser
	fuzzStreamProgress() FuzzProgress
	fuzzStreamDeadlineFail() bool
}

// fuzzEventWriter turns one stream of an attempt into events. The controller
// serializes delivery; this writer only splits and filters.
type fuzzEventWriter struct {
	controller *FuzzController
	attempt    *fuzzAttemptState
	stream     string
	label      string
	filter     lineFilter
	buf        []byte
}

func (w *fuzzEventWriter) Write(p []byte) (int, error) {
	splitLines(p, &w.buf, w.write)
	return len(p), nil
}

func (w *fuzzEventWriter) write(line []byte, continued bool) {
	text, emit := w.filter.accept(line, continued, w.label)
	if !emit {
		return
	}
	w.controller.emitEvent(w.attempt, w.stream, text)
}

func (w *fuzzEventWriter) Close() error {
	flushPartial(&w.buf, w.write)
	return nil
}

func (w *fuzzEventWriter) fuzzStreamProgress() FuzzProgress { return w.filter.progress }

func (w *fuzzEventWriter) fuzzStreamDeadlineFail() bool { return w.filter.deadlineFail }

// fuzzConsoleWriter is lineWriter's view of one stream: the filtered payload
// is written to the console behind the shared mutex, prefixed with the
// target's label.
type fuzzConsoleWriter struct {
	dst   io.Writer
	label string
	mu    *sync.Mutex
	lineFilter
	buf []byte
}

func (w *fuzzConsoleWriter) Write(p []byte) (int, error) {
	splitLines(p, &w.buf, w.write)
	return len(p), nil
}

func (w *fuzzConsoleWriter) write(line []byte, continued bool) {
	text, emit := w.lineFilter.accept(line, continued, w.label)
	if !emit {
		return
	}
	w.mu.Lock()
	defer w.mu.Unlock()
	fmt.Fprintf(w.dst, "[%s] %s\n", w.label, text)
}

func (w *fuzzConsoleWriter) Close() error {
	flushPartial(&w.buf, w.write)
	return nil
}

func (w *fuzzConsoleWriter) fuzzStreamProgress() FuzzProgress { return w.lineFilter.progress }

func (w *fuzzConsoleWriter) fuzzStreamDeadlineFail() bool { return w.lineFilter.deadlineFail }
