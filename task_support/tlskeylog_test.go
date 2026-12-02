package main

import (
	"io"
	"log"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"testing"

	"github.com/securego/gosec/v2"
	"github.com/securego/gosec/v2/analyzers"
	"github.com/securego/gosec/v2/issue"
)

// G126 is an SSA analyzer. The tests below generate complete, compilable
// synthetic Go modules in a temporary directory and scan them through the
// real gosec.Analyzer.Process pipeline. No scanned package is executed and no
// TLS connection is ever created: every KeyLogWriter value is an in-memory
// bytes.Buffer or io.Discard.

const g126GoMod = "module g126synth\n\ngo 1.26.0\n"

// g126File associates a synthetic source with its module-relative path.
type g126File struct {
	path    string
	content string
}

func writeG126Module(t *testing.T, files []g126File) string {
	t.Helper()
	root := filepath.Join(t.TempDir(), "g126synth")
	if err := os.MkdirAll(root, 0o755); err != nil {
		t.Fatalf("create module root: %v", err)
	}
	if err := os.WriteFile(filepath.Join(root, "go.mod"), []byte(g126GoMod), 0o600); err != nil {
		t.Fatalf("write go.mod: %v", err)
	}
	for _, f := range files {
		full := filepath.Join(root, f.path)
		if err := os.MkdirAll(filepath.Dir(full), 0o755); err != nil {
			t.Fatalf("create directory for %s: %v", f.path, err)
		}
		if err := os.WriteFile(full, []byte(f.content), 0o600); err != nil {
			t.Fatalf("write %s: %v", f.path, err)
		}
	}
	return root
}

// scanG126 runs only the G126 analyzer over dir, exactly as a consumer would
// through gosec.Analyzer.Process. It returns the unsuppressed issues and the
// scan metrics (NumFound also counts findings removed by #nosec directives).
func scanG126(t *testing.T, dir string) ([]*issue.Issue, *gosec.Metrics) {
	t.Helper()
	scanner := gosec.NewAnalyzer(gosec.NewConfig(), false, false, false, 1, log.New(io.Discard, "", 0))
	scanner.LoadAnalyzers(analyzers.Generate(false, analyzers.NewAnalyzerFilter(false, "G126")).AnalyzersInfo())
	if err := scanner.Process(nil, dir); err != nil {
		t.Fatalf("process %s: %v", dir, err)
	}
	issues, metrics, scanErrors := scanner.Report()
	if len(scanErrors) != 0 {
		t.Fatalf("unexpected scan errors: %v", scanErrors)
	}
	for _, iss := range issues {
		if iss.RuleID != "G126" {
			t.Fatalf("unexpected rule %s (only G126 was loaded)", iss.RuleID)
		}
	}
	return issues, metrics
}

// sourceLine returns the 1-based line of the first source line containing
// marker. Markers live on the same line as the call whose number is checked.
func sourceLine(t *testing.T, src, marker string) string {
	t.Helper()
	for i, line := range strings.Split(src, "\n") {
		if strings.Contains(line, marker) {
			return strconv.Itoa(i + 1)
		}
	}
	t.Fatalf("marker %q not found in source", marker)
	return ""
}

func issueKeys(issues []*issue.Issue) map[string]int {
	keys := make(map[string]int)
	for _, iss := range issues {
		keys[filepath.Base(iss.File)+":"+iss.Line]++
	}
	return keys
}

const branchSource = `package branchstate

import (
	"bytes"
	"crypto/tls"
	"net"
)

// One branch enables the writer on a and selects it; the other branch keeps b
// disabled. A definitely-enabled path reaches the call, so it must report.
func oneBranchEnabled(cond bool, conn net.Conn) {
	a := &tls.Config{}
	b := &tls.Config{}
	var cfg *tls.Config
	if cond {
		a.KeyLogWriter = &bytes.Buffer{}
		cfg = a
	} else {
		b.KeyLogWriter = nil
		cfg = b
	}
	tls.Client(conn, cfg) // WANT one-branch-enabled
}

// Both branches keep the field disabled: no report.
func bothBranchesOff(cond bool, conn net.Conn) {
	a := &tls.Config{}
	b := &tls.Config{}
	var cfg *tls.Config
	if cond {
		cfg = a
	} else {
		b.KeyLogWriter = nil
		cfg = b
	}
	tls.Client(conn, cfg) // WANT-NEG both-branches-off
}

// b is enabled on the branch that never selects it; a stays disabled and is
// always selected, so no report. The unselected object's state must not leak.
func unselectedObjectStaysClean(cond bool, conn net.Conn) {
	a := &tls.Config{}
	b := &tls.Config{}
	var cfg *tls.Config
	if cond {
		b.KeyLogWriter = &bytes.Buffer{}
		cfg = a
	} else {
		cfg = a
	}
	tls.Client(conn, cfg) // WANT-NEG unselected-object
}

// Enable then clear on one straight-line path: the field is nil at the call.
func enableThenClear(conn net.Conn) {
	cfg := &tls.Config{}
	cfg.KeyLogWriter = &bytes.Buffer{}
	cfg.KeyLogWriter = nil
	tls.Server(conn, cfg) // WANT-NEG enable-then-clear
}

// Clear then enable on one straight-line path: the field is set at the call.
func clearThenEnable(conn net.Conn) {
	cfg := &tls.Config{}
	cfg.KeyLogWriter = nil
	cfg.KeyLogWriter = &bytes.Buffer{}
	tls.Server(conn, cfg) // WANT clear-then-enable
}

// A loop back edge repeatedly enables the field, then it is cleared after the
// loop. The fixpoint must converge on the disabled post-loop state.
func loopBackConverges(conn net.Conn) {
	cfg := &tls.Config{}
	for i := 0; i < 3; i++ {
		cfg.KeyLogWriter = &bytes.Buffer{}
	}
	cfg.KeyLogWriter = nil
	tls.Client(conn, cfg) // WANT-NEG loop-back
}

// Two enabled branches merge into one call site: exactly one finding.
func mergedSingleSite(cond bool, conn net.Conn) {
	cfg := &tls.Config{}
	if cond {
		cfg.KeyLogWriter = &bytes.Buffer{}
	} else {
		cfg.KeyLogWriter = &bytes.Buffer{}
	}
	tls.Client(conn, cfg) // WANT merged-single-site
}

// Back edge carries an enabled state with no clearing write afterwards. The
// fixpoint must still terminate and keep the enabled state.
func loopBackStaysEnabled(conn net.Conn) {
	cfg := &tls.Config{}
	for i := 0; i < 3; i++ {
		cfg.KeyLogWriter = &bytes.Buffer{}
	}
	tls.Client(conn, cfg) // WANT loop-back-enabled
}
`

func TestTLSKeyLogBranchState(t *testing.T) {
	root := writeG126Module(t, []g126File{{path: filepath.Join("branchstate", "branch.go"), content: branchSource}})
	issues, _ := scanG126(t, filepath.Join(root, "branchstate"))
	keys := issueKeys(issues)

	expected := map[string]int{
		"branch.go:" + sourceLine(t, branchSource, "WANT one-branch-enabled"): 1,
		"branch.go:" + sourceLine(t, branchSource, "WANT clear-then-enable"):  1,
		"branch.go:" + sourceLine(t, branchSource, "WANT merged-single-site"): 1,
		"branch.go:" + sourceLine(t, branchSource, "WANT loop-back-enabled"):  1,
	}
	if len(keys) != len(expected) {
		t.Fatalf("expected %d findings %v, got %d: %v", len(expected), expected, len(keys), keys)
	}
	for key, count := range expected {
		if keys[key] != count {
			t.Fatalf("expected %d finding(s) at %s, got %d (all: %v)", count, key, keys[key], keys)
		}
	}
	for _, marker := range []string{
		"WANT-NEG both-branches-off",
		"WANT-NEG unselected-object",
		"WANT-NEG enable-then-clear",
		"WANT-NEG loop-back",
	} {
		key := "branch.go:" + sourceLine(t, branchSource, marker)
		if keys[key] != 0 {
			t.Fatalf("negative case %s unexpectedly reported: %v", marker, keys)
		}
	}
}

const cloneSource = `package clonestate

import (
	"bytes"
	"crypto/tls"
	"net"
)

// Clone snapshots the enabled field; clearing the original afterwards must
// not change the clone handed to tls.Client.
func cloneRetainsSnapshot(conn net.Conn) {
	cfg := &tls.Config{KeyLogWriter: &bytes.Buffer{}}
	clone := cfg.Clone()
	cfg.KeyLogWriter = nil
	tls.Client(conn, clone) // WANT clone-retains
	tls.Client(conn, cfg)   // WANT-NEG original-cleared
}

// Clearing the field before cloning means the clone starts disabled.
func cloneAfterClear(conn net.Conn) {
	cfg := &tls.Config{KeyLogWriter: &bytes.Buffer{}}
	cfg.KeyLogWriter = nil
	clone := cfg.Clone()
	tls.Client(conn, clone) // WANT-NEG clone-after-clear
}

// Cloning a never-configured Config keeps the field disabled.
func cloneDefaultConfig(conn net.Conn) {
	cfg := &tls.Config{}
	clone := cfg.Clone()
	tls.Client(conn, clone) // WANT-NEG clone-default
}
`

func TestTLSKeyLogClone(t *testing.T) {
	root := writeG126Module(t, []g126File{{path: filepath.Join("clonestate", "clone.go"), content: cloneSource}})
	issues, _ := scanG126(t, filepath.Join(root, "clonestate"))
	keys := issueKeys(issues)

	expected := map[string]int{
		"clone.go:" + sourceLine(t, cloneSource, "WANT clone-retains"): 1,
	}
	if len(keys) != len(expected) {
		t.Fatalf("expected %d findings %v, got %d: %v", len(expected), expected, len(keys), keys)
	}
	for key, count := range expected {
		if keys[key] != count {
			t.Fatalf("expected %d finding(s) at %s, got %d (all: %v)", count, key, keys[key], keys)
		}
	}
	for _, marker := range []string{
		"WANT-NEG original-cleared",
		"WANT-NEG clone-after-clear",
		"WANT-NEG clone-default",
	} {
		key := "clone.go:" + sourceLine(t, cloneSource, marker)
		if keys[key] != 0 {
			t.Fatalf("negative case %s unexpectedly reported: %v", marker, keys)
		}
	}
}

const localSource = `package localcalls

import (
	"bytes"
	"crypto/tls"
	"io"
	"net"
)

// Constructor returning a fresh configuration.
func newConfig(w io.Writer) *tls.Config {
	return &tls.Config{KeyLogWriter: w}
}

// Mutator writing through the passed pointer.
func enableKeyLog(cfg *tls.Config, w io.Writer) {
	cfg.KeyLogWriter = w
}

// Mutator clearing the field.
func clearKeyLog(cfg *tls.Config) {
	cfg.KeyLogWriter = nil
}

// Passthrough helper returning its argument unchanged.
func passThrough(cfg *tls.Config) *tls.Config {
	return cfg
}

// Same-package methods are helpers whose receiver is the first argument.
type configBuilder struct{}

func (configBuilder) enable(cfg *tls.Config) {
	cfg.KeyLogWriter = &bytes.Buffer{}
}

func (configBuilder) build(w io.Writer) *tls.Config {
	return &tls.Config{KeyLogWriter: w}
}

func constructorEnabled(conn net.Conn) {
	cfg := newConfig(&bytes.Buffer{})
	tls.Client(conn, cfg) // WANT constructor-enabled
}

func constructorUnknownWriter(conn net.Conn, w io.Writer) {
	cfg := newConfig(w)
	tls.Client(conn, cfg) // WANT-NEG constructor-unknown
}

func mutatorEnables(conn net.Conn) {
	cfg := &tls.Config{}
	enableKeyLog(cfg, &bytes.Buffer{})
	tls.Client(conn, cfg) // WANT mutator-enables
}

func mutatorClears(conn net.Conn) {
	cfg := &tls.Config{}
	enableKeyLog(cfg, nil)
	tls.Client(conn, cfg) // WANT-NEG mutator-clears
}

func passthroughKeepsState(conn net.Conn) {
	cfg := &tls.Config{KeyLogWriter: &bytes.Buffer{}}
	tls.Client(conn, passThrough(cfg)) // WANT passthrough
}

func nestedDirectCalls(conn net.Conn) {
	tls.Client(conn, passThrough(newConfig(&bytes.Buffer{}))) // WANT nested
}

// The same helper applied to two objects must keep their states separate.
func sameHelperTwoObjects(conn net.Conn) {
	a := &tls.Config{}
	b := &tls.Config{}
	enableKeyLog(a, &bytes.Buffer{})
	enableKeyLog(b, nil)
	tls.Client(conn, a) // WANT helper-object-a
	tls.Client(conn, b) // WANT-NEG helper-object-b
}

// Enabling then disabling the same object through helpers ends disabled.
func enableThenDisableThroughHelpers(conn net.Conn) {
	cfg := &tls.Config{}
	enableKeyLog(cfg, &bytes.Buffer{})
	clearKeyLog(cfg)
	tls.Client(conn, cfg) // WANT-NEG helper-disabled
}

func methodMutatorEnables(conn net.Conn) {
	cfg := &tls.Config{}
	var b configBuilder
	b.enable(cfg)
	tls.Client(conn, cfg) // WANT method-mutator
}

func methodConstructorEnabled(conn net.Conn) {
	var b configBuilder
	cfg := b.build(&bytes.Buffer{})
	tls.Client(conn, cfg) // WANT method-constructor
}

// Chained helper: mutates the pointer and returns the same configuration.
func chainEnable(cfg *tls.Config, w io.Writer) *tls.Config {
	cfg.KeyLogWriter = w
	return cfg
}

func chainedMutatorAndResult(conn net.Conn) {
	tls.Client(conn, chainEnable(&tls.Config{}, &bytes.Buffer{})) // WANT chain
}

// Constructor returning the configuration inside a tuple.
func tupleNew(w io.Writer) (*tls.Config, error) {
	return &tls.Config{KeyLogWriter: w}, nil
}

func tupleConstructorEnabled(conn net.Conn) {
	cfg, _ := tupleNew(&bytes.Buffer{})
	tls.Client(conn, cfg) // WANT tuple-constructor
}

// Helper containing its own branch: states are joined at its return points.
func maybeEnable(cfg *tls.Config, cond bool) {
	if cond {
		cfg.KeyLogWriter = &bytes.Buffer{}
	}
}

func helperBranchHasEnabledPath(conn net.Conn, cond bool) {
	cfg := &tls.Config{}
	maybeEnable(cfg, cond)
	tls.Client(conn, cfg) // WANT helper-branch
}
`

func TestTLSKeyLogLocalCalls(t *testing.T) {
	root := writeG126Module(t, []g126File{{path: filepath.Join("localcalls", "local.go"), content: localSource}})
	issues, _ := scanG126(t, filepath.Join(root, "localcalls"))
	keys := issueKeys(issues)

	expected := map[string]int{
		"local.go:" + sourceLine(t, localSource, "WANT constructor-enabled"): 1,
		"local.go:" + sourceLine(t, localSource, "WANT mutator-enables"):     1,
		"local.go:" + sourceLine(t, localSource, "WANT passthrough"):         1,
		"local.go:" + sourceLine(t, localSource, "WANT nested"):              1,
		"local.go:" + sourceLine(t, localSource, "WANT helper-object-a"):     1,
		"local.go:" + sourceLine(t, localSource, "WANT method-mutator"):      1,
		"local.go:" + sourceLine(t, localSource, "WANT method-constructor"):  1,
		"local.go:" + sourceLine(t, localSource, "WANT chain"):               1,
		"local.go:" + sourceLine(t, localSource, "WANT tuple-constructor"):   1,
		"local.go:" + sourceLine(t, localSource, "WANT helper-branch"):       1,
	}
	if len(keys) != len(expected) {
		t.Fatalf("expected %d findings %v, got %d: %v", len(expected), expected, len(keys), keys)
	}
	for key, count := range expected {
		if keys[key] != count {
			t.Fatalf("expected %d finding(s) at %s, got %d (all: %v)", count, key, keys[key], keys)
		}
	}
	for _, marker := range []string{
		"WANT-NEG constructor-unknown",
		"WANT-NEG mutator-clears",
		"WANT-NEG helper-object-b",
		"WANT-NEG helper-disabled",
	} {
		key := "local.go:" + sourceLine(t, localSource, marker)
		if keys[key] != 0 {
			t.Fatalf("negative case %s unexpectedly reported: %v", marker, keys)
		}
	}
}

const boundaryExtSource = `package ext

import "crypto/tls"

// ExternalMutator is outside the analyzed package; callers must treat
// configurations passed to it as unknown.
func ExternalMutator(cfg *tls.Config) {
	cfg.KeyLogWriter = nil
}

// ExternalConstructor builds a configuration outside the analyzed package.
func ExternalConstructor() *tls.Config {
	return &tls.Config{KeyLogWriter: nil}
}
`

const boundarySource = `package boundary

import (
	"bytes"
	"crypto/tls"
	"io"
	"net"

	"g126synth/boundary/ext"
)

type configMaker interface {
	Make() *tls.Config
}

type realMaker struct{}

func (realMaker) Make() *tls.Config {
	return &tls.Config{KeyLogWriter: &bytes.Buffer{}}
}

type fakeTLS struct{}

// Same name as crypto/tls.Client but a different receiver: must be ignored.
func (f *fakeTLS) Client(conn net.Conn) {}

func allThreeEntryPoints(conn net.Conn, ln net.Listener) net.Listener {
	clientCfg := &tls.Config{KeyLogWriter: &bytes.Buffer{}}
	tls.Client(conn, clientCfg) // WANT entry-client

	serverCfg := &tls.Config{KeyLogWriter: &bytes.Buffer{}}
	tls.Server(conn, serverCfg) // WANT entry-server

	listenerCfg := &tls.Config{KeyLogWriter: &bytes.Buffer{}}
	return tls.NewListener(ln, listenerCfg) // WANT entry-listener
}

func sameNameMethodIgnored(conn net.Conn) {
	fake := &fakeTLS{}
	fake.Client(conn) // WANT-NEG same-name-method
}

func constructedButNotHandedOff() *tls.Config {
	cfg := &tls.Config{KeyLogWriter: &bytes.Buffer{}}
	return cfg // WANT-NEG not-handed-off
}

func unknownWriterParameter(conn net.Conn, w io.Writer) {
	cfg := &tls.Config{KeyLogWriter: w}
	tls.Client(conn, cfg) // WANT-NEG unknown-writer
}

func closureCaptureDegrades(conn net.Conn) {
	cfg := &tls.Config{}
	setup := func() {
		cfg.KeyLogWriter = &bytes.Buffer{}
	}
	setup()
	tls.Client(conn, cfg) // WANT-NEG closure
}

func goroutineDegrades(conn net.Conn) {
	cfg := &tls.Config{KeyLogWriter: &bytes.Buffer{}}
	go func(c *tls.Config) {
		_ = c
	}(cfg)
	tls.Client(conn, cfg) // WANT-NEG goroutine
}

func interfaceDispatchDegrades(conn net.Conn) {
	var maker configMaker = realMaker{}
	cfg := maker.Make()
	tls.Client(conn, cfg) // WANT-NEG interface
}

func recursiveSet(cfg *tls.Config, n int) {
	if n <= 0 {
		return
	}
	cfg.KeyLogWriter = &bytes.Buffer{}
	recursiveSet(cfg, n-1)
}

func recursionDegrades(conn net.Conn) {
	cfg := &tls.Config{}
	recursiveSet(cfg, 2)
	tls.Client(conn, cfg) // WANT-NEG recursion
}

func externalHelpersDegrade(conn net.Conn) {
	tainted := &tls.Config{}
	safe := &tls.Config{KeyLogWriter: &bytes.Buffer{}}
	ext.ExternalMutator(tainted)
	tls.Client(conn, safe)    // WANT independent-safe
	tls.Client(conn, tainted) // WANT-NEG external-mutator

	built := ext.ExternalConstructor()
	tls.Client(conn, built) // WANT-NEG external-constructor
}

func suppressedByRuleID(conn net.Conn) *tls.Conn {
	cfg := &tls.Config{KeyLogWriter: &bytes.Buffer{}}
	return tls.Client(conn, cfg) // #nosec G126 -- WANT-NEG suppressed-rule
}

func suppressedNaked(conn net.Conn) *tls.Conn {
	cfg := &tls.Config{KeyLogWriter: &bytes.Buffer{}}
	return tls.Client(conn, cfg) // #nosec -- WANT-NEG suppressed-naked
}
`

func TestTLSKeyLogBoundary(t *testing.T) {
	// The analyzer must be registered with the SSA rule list like the others.
	list := analyzers.Generate(false)
	def, ok := list.Analyzers["G126"]
	if !ok {
		t.Fatal("G126 is not registered in analyzers.Generate")
	}
	if def.Create == nil {
		t.Fatal("G126 definition has no analyzer factory")
	}

	root := writeG126Module(t, []g126File{
		{path: filepath.Join("boundary", "ext", "ext.go"), content: boundaryExtSource},
		{path: filepath.Join("boundary", "boundary.go"), content: boundarySource},
	})
	issues, metrics := scanG126(t, filepath.Join(root, "boundary"))
	keys := issueKeys(issues)

	expected := map[string]int{
		"boundary.go:" + sourceLine(t, boundarySource, "WANT entry-client"):     1,
		"boundary.go:" + sourceLine(t, boundarySource, "WANT entry-server"):     1,
		"boundary.go:" + sourceLine(t, boundarySource, "WANT entry-listener"):   1,
		"boundary.go:" + sourceLine(t, boundarySource, "WANT independent-safe"): 1,
	}
	if len(keys) != len(expected) {
		t.Fatalf("expected %d findings %v, got %d: %v", len(expected), expected, len(keys), keys)
	}
	for key, count := range expected {
		if keys[key] != count {
			t.Fatalf("expected %d finding(s) at %s, got %d (all: %v)", count, key, keys[key], keys)
		}
	}
	// The two #nosec call sites still count as found findings but are filtered
	// out of the returned issues, proving suppression works end to end.
	if metrics.NumFound != len(expected)+2 {
		t.Fatalf("expected %d found findings including 2 suppressed, got %d", len(expected)+2, metrics.NumFound)
	}
	for _, marker := range []string{
		"WANT-NEG same-name-method",
		"WANT-NEG not-handed-off",
		"WANT-NEG unknown-writer",
		"WANT-NEG closure",
		"WANT-NEG goroutine",
		"WANT-NEG interface",
		"WANT-NEG recursion",
		"WANT-NEG external-mutator",
		"WANT-NEG external-constructor",
		"WANT-NEG suppressed-rule",
		"WANT-NEG suppressed-naked",
	} {
		key := "boundary.go:" + sourceLine(t, boundarySource, marker)
		if keys[key] != 0 {
			t.Fatalf("negative case %s unexpectedly reported: %v", marker, keys)
		}
	}

	// Every finding must carry the single fixed G126 message.
	for _, iss := range issues {
		if iss.What != "TLS KeyLogWriter remains enabled on the configuration passed to crypto/tls" {
			t.Fatalf("unexpected message %q", iss.What)
		}
	}
}
