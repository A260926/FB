package actionlint

import (
	"fmt"
	"io"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// writeWorkflowFiles creates a project directory in a temporary directory and writes the
// given workflow files into it. The keys of the files map are relative file paths from the
// project root directory.
func writeWorkflowFiles(t *testing.T, files map[string]string) (*Project, string) {
	t.Helper()
	dir := t.TempDir()
	for name, content := range files {
		p := filepath.Join(dir, filepath.FromSlash(name))
		if err := os.MkdirAll(filepath.Dir(p), 0o755); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(p, []byte(content), 0o644); err != nil {
			t.Fatal(err)
		}
	}
	proj, err := NewProject(dir)
	if err != nil {
		t.Fatal(err)
	}
	return proj, dir
}

// lintFileWithReusablePerms lints the given workflow file with the
// "reusable-workflow-permissions" rule enabled and returns all errors reported by the rule.
func lintFileWithReusablePerms(t *testing.T, proj *Project, dir string, cfg *ReusableWorkflowPermissionsConfig, file string) []*Error {
	t.Helper()
	opts := &LinterOptions{
		WorkingDir:                  dir,
		ReusableWorkflowPermissions: cfg,
	}
	l, err := NewLinter(io.Discard, opts)
	if err != nil {
		t.Fatal(err)
	}
	errs, err := l.LintFiles([]string{filepath.Join(dir, filepath.FromSlash(file))}, proj)
	if err != nil {
		t.Fatal(err)
	}
	ret := []*Error{}
	for _, e := range errs {
		if e.Kind == "reusable-workflow-permissions" {
			ret = append(ret, e)
		}
	}
	return ret
}

// lineOf returns a 1-based line number of the first line which contains the given string.
func lineOf(t *testing.T, content, s string) int {
	t.Helper()
	for i, l := range strings.Split(content, "\n") {
		if strings.Contains(l, s) {
			return i + 1
		}
	}
	t.Fatalf("%q is not found in\n%s", s, content)
	return 0
}

// lineOfAfter returns a 1-based line number of the first line which contains s and which
// comes after the first line containing after.
func lineOfAfter(t *testing.T, content, after, s string) int {
	t.Helper()
	lines := strings.Split(content, "\n")
	start := 0
	for i, l := range lines {
		if strings.Contains(l, after) {
			start = i
			break
		}
	}
	for i := start; i < len(lines); i++ {
		if strings.Contains(lines[i], s) {
			return i + 1
		}
	}
	t.Fatalf("%q after %q is not found in\n%s", s, after, content)
	return 0
}

func checkErrorMessage(t *testing.T, err *Error, wants []string) {
	t.Helper()
	for _, w := range wants {
		if !strings.Contains(err.Message, w) {
			t.Errorf("%q should be contained in error message %q", w, err.Message)
		}
	}
}

// reusableWorkflowsForPermTest is a set of workflow files shared by the tests. The "deploy"
// job in shared.yml and the "publish" job in nested.yml are the local release steps whose
// permissions are required statically.
var reusableWorkflowsForPermTest = map[string]string{
	".github/workflows/shared.yml": `on:
  workflow_call:

jobs:
  deploy:
    runs-on: ubuntu-latest
    steps:
      - run: ./deploy.sh
`,
	".github/workflows/nested.yml": `on:
  workflow_call:

jobs:
  publish:
    runs-on: ubuntu-latest
    steps:
      - run: ./publish.sh
`,
	".github/workflows/release-ok.yml": `on: push

permissions:
  contents: write

jobs:
  call:
    uses: ./.github/workflows/shared.yml
`,
	".github/workflows/release-restricted.yml": `on: push

permissions:
  contents: read

jobs:
  call:
    uses: ./.github/workflows/shared.yml
`,
}

func reusablePermsTestConfig() *ReusableWorkflowPermissionsConfig {
	return &ReusableWorkflowPermissionsConfig{
		DefaultPermissions: map[string]string{
			"contents": "read",
			"id-token": "write",
		},
		Requirements: []StepPermissionRequirement{
			{
				Workflow:    "./.github/workflows/shared.yml",
				Job:         "deploy",
				Permissions: map[string]string{"contents": "write"},
			},
			{
				Workflow:    "./.github/workflows/nested.yml",
				Job:         "publish",
				Permissions: map[string]string{"id-token": "write"},
			},
		},
	}
}

// TestRuleReusableWorkflowPermissionsSharedStepAcrossChains tests that the same shared step
// is checked per call chain; it is reported on the restricted chain only and the diagnostics
// do not leak into the chain which grants the permission.
func TestRuleReusableWorkflowPermissionsSharedStepAcrossChains(t *testing.T) {
	proj, dir := writeWorkflowFiles(t, reusableWorkflowsForPermTest)
	cfg := reusablePermsTestConfig()

	t.Run("chain granting the permission is not reported", func(t *testing.T) {
		errs := lintFileWithReusablePerms(t, proj, dir, cfg, ".github/workflows/release-ok.yml")
		if len(errs) != 0 {
			t.Fatalf("no error should be reported but got: %v", errs)
		}
	})

	t.Run("restricted chain is reported at the earliest restricting line", func(t *testing.T) {
		errs := lintFileWithReusablePerms(t, proj, dir, cfg, ".github/workflows/release-restricted.yml")
		if len(errs) != 1 {
			t.Fatalf("one error should be reported but got: %v", errs)
		}
		err := errs[0]
		want := lineOf(t, reusableWorkflowsForPermTest[".github/workflows/release-restricted.yml"], "permissions:")
		if err.Line != want {
			t.Errorf("error should be at line %d but got line %d: %v", want, err.Line, err)
		}
		checkErrorMessage(t, err, []string{
			`job "deploy" in "./.github/workflows/shared.yml"`,
			`requires permission "contents: write"`,
			`grants at most "contents: read"`,
			"first restricted by workflow-level permissions at line",
			"of this workflow",
		})
	})

	t.Run("shared workflow linted as a root is an independent path", func(t *testing.T) {
		// The configured default permissions are "contents: read" so the requirement is
		// not satisfied on this path either. The culprit is the configured default, which
		// has no source line, so the error is positioned at the job.
		errs := lintFileWithReusablePerms(t, proj, dir, cfg, ".github/workflows/shared.yml")
		if len(errs) != 1 {
			t.Fatalf("one error should be reported but got: %v", errs)
		}
		err := errs[0]
		want := lineOf(t, reusableWorkflowsForPermTest[".github/workflows/shared.yml"], "deploy:")
		if err.Line != want {
			t.Errorf("error should be at line %d but got line %d: %v", want, err.Line, err)
		}
		checkErrorMessage(t, err, []string{
			`job "deploy" in this workflow`,
			`requires permission "contents: write"`,
			"first restricted by the configured default permissions",
		})
	})
}

// TestRuleReusableWorkflowPermissionsExplicitEmptyPermissions tests that an explicit empty
// "permissions: {}" block drops all permissions while an omitted "permissions:" block inherits
// the permissions from the caller.
func TestRuleReusableWorkflowPermissionsExplicitEmptyPermissions(t *testing.T) {
	emptyCall := `on: push

permissions:
  contents: write

jobs:
  call:
    permissions: {}
    uses: ./.github/workflows/shared.yml
`
	inheritCall := `on: push

permissions:
  contents: write

jobs:
  call:
    uses: ./.github/workflows/shared.yml
`
	files := map[string]string{
		".github/workflows/empty-call.yml":   emptyCall,
		".github/workflows/inherit-call.yml": inheritCall,
	}
	for k, v := range reusableWorkflowsForPermTest {
		files[k] = v
	}
	proj, dir := writeWorkflowFiles(t, files)
	cfg := reusablePermsTestConfig()

	t.Run("explicit empty permissions drop the granted permissions", func(t *testing.T) {
		errs := lintFileWithReusablePerms(t, proj, dir, cfg, ".github/workflows/empty-call.yml")
		if len(errs) != 1 {
			t.Fatalf("one error should be reported but got: %v", errs)
		}
		err := errs[0]
		want := lineOf(t, emptyCall, "permissions: {}")
		if err.Line != want {
			t.Errorf("error should be at line %d but got line %d: %v", want, err.Line, err)
		}
		checkErrorMessage(t, err, []string{
			`job "deploy" in "./.github/workflows/shared.yml"`,
			`grants at most "contents: none"`,
			`first restricted by permissions of job "call" at line`,
		})
	})

	t.Run("omitted permissions inherit the granted permissions", func(t *testing.T) {
		errs := lintFileWithReusablePerms(t, proj, dir, cfg, ".github/workflows/inherit-call.yml")
		if len(errs) != 0 {
			t.Fatalf("no error should be reported but got: %v", errs)
		}
	})
}

// TestRuleReusableWorkflowPermissionsNestedChains tests a call chain across three workflow
// files. The error must point out the step, the required scope, and the earliest line on the
// path which made the scope unavailable even when the line is in another workflow file.
func TestRuleReusableWorkflowPermissionsNestedChains(t *testing.T) {
	mid := `on:
  workflow_call:

permissions:
  id-token: none

jobs:
  inner:
    uses: ./.github/workflows/nested.yml
`
	deepRoot := `on: push

permissions:
  id-token: write

jobs:
  call:
    uses: ./.github/workflows/mid.yml
`
	files := map[string]string{
		".github/workflows/mid.yml":       mid,
		".github/workflows/deep-root.yml": deepRoot,
	}
	for k, v := range reusableWorkflowsForPermTest {
		files[k] = v
	}
	proj, dir := writeWorkflowFiles(t, files)
	cfg := reusablePermsTestConfig()

	t.Run("culprit in a called workflow is reported at the call entering the chain", func(t *testing.T) {
		errs := lintFileWithReusablePerms(t, proj, dir, cfg, ".github/workflows/deep-root.yml")
		if len(errs) != 1 {
			t.Fatalf("one error should be reported but got: %v", errs)
		}
		err := errs[0]
		want := lineOf(t, deepRoot, "uses: ./.github/workflows/mid.yml")
		if err.Line != want {
			t.Errorf("error should be at line %d but got line %d: %v", want, err.Line, err)
		}
		checkErrorMessage(t, err, []string{
			`job "publish" in "./.github/workflows/nested.yml"`,
			`requires permission "id-token: write"`,
			`grants at most "id-token: none"`,
			fmt.Sprintf(`first restricted by workflow-level permissions of "./.github/workflows/mid.yml" at line %d`, lineOf(t, mid, "permissions:")),
		})
	})

	t.Run("same chain is not reported twice", func(t *testing.T) {
		// The middle workflow restricts the scope at its workflow-level permissions and the
		// requirement fails once at the leaf. Only one error must be reported for the chain.
		errs := lintFileWithReusablePerms(t, proj, dir, cfg, ".github/workflows/mid.yml")
		if len(errs) != 1 {
			t.Fatalf("one error should be reported but got: %v", errs)
		}
		err := errs[0]
		want := lineOf(t, mid, "permissions:")
		if err.Line != want {
			t.Errorf("error should be at line %d but got line %d: %v", want, err.Line, err)
		}
	})
}

// TestRuleReusableWorkflowPermissionsPartialFailures tests that unverifiable calls (external
// workflow references, unreadable files, and call cycles) are reported with their positions
// and that the independent healthy chains in the same workflow are still checked.
func TestRuleReusableWorkflowPermissionsPartialFailures(t *testing.T) {
	mixed := `on: push

permissions:
  contents: write
  id-token: write

jobs:
  ok-call:
    uses: ./.github/workflows/shared.yml
  restricted-call:
    permissions:
      contents: read
    uses: ./.github/workflows/shared.yml
  external-call:
    uses: octo-org/repo/.github/workflows/scan.yml@v1
  missing-call:
    uses: ./.github/workflows/does-not-exist.yml
`
	cycleA := `on: push

jobs:
  call:
    uses: ./.github/workflows/cycle-b.yml
`
	cycleB := `on:
  workflow_call:

jobs:
  call:
    uses: ./.github/workflows/cycle-a.yml
`
	expr := `on:
  workflow_dispatch:
    inputs:
      target:
        type: string

jobs:
  call:
    uses: ${{ inputs.target }}
`
	files := map[string]string{
		".github/workflows/mixed.yml":   mixed,
		".github/workflows/cycle-a.yml": cycleA,
		".github/workflows/cycle-b.yml": cycleB,
		".github/workflows/expr.yml":    expr,
	}
	for k, v := range reusableWorkflowsForPermTest {
		files[k] = v
	}
	proj, dir := writeWorkflowFiles(t, files)
	cfg := reusablePermsTestConfig()

	t.Run("failures and healthy chains coexist in one workflow", func(t *testing.T) {
		errs := lintFileWithReusablePerms(t, proj, dir, cfg, ".github/workflows/mixed.yml")
		if len(errs) != 3 {
			t.Fatalf("three errors should be reported but got: %v", errs)
		}

		byLine := map[int]*Error{}
		for _, e := range errs {
			byLine[e.Line] = e
		}

		restricted := lineOfAfter(t, mixed, "restricted-call:", "permissions:")
		e, ok := byLine[restricted]
		if !ok {
			t.Fatalf("no error at line %d (permissions of restricted-call): %v", restricted, errs)
		}
		checkErrorMessage(t, e, []string{
			`job "deploy" in "./.github/workflows/shared.yml"`,
			`grants at most "contents: read"`,
			`first restricted by permissions of job "restricted-call" at line`,
		})

		external := lineOf(t, mixed, "uses: octo-org/repo/.github/workflows/scan.yml@v1")
		e, ok = byLine[external]
		if !ok {
			t.Fatalf("no error at line %d (external call): %v", external, errs)
		}
		checkErrorMessage(t, e, []string{
			`"octo-org/repo/.github/workflows/scan.yml@v1"`,
			"cannot be checked",
			"is not local to this repository",
		})

		missing := lineOf(t, mixed, "uses: ./.github/workflows/does-not-exist.yml")
		e, ok = byLine[missing]
		if !ok {
			t.Fatalf("no error at line %d (missing file call): %v", missing, errs)
		}
		checkErrorMessage(t, e, []string{
			`"./.github/workflows/does-not-exist.yml"`,
			"cannot be checked",
			"could not read the reusable workflow file",
		})

		for _, e := range errs {
			if strings.Contains(e.Message, "ok-call") {
				t.Errorf("the healthy chain should not be reported: %v", e)
			}
		}
	})

	t.Run("call cycle is reported at the call entering the cycle", func(t *testing.T) {
		errs := lintFileWithReusablePerms(t, proj, dir, cfg, ".github/workflows/cycle-a.yml")
		if len(errs) != 1 {
			t.Fatalf("one error should be reported but got: %v", errs)
		}
		err := errs[0]
		want := lineOf(t, cycleA, "uses: ./.github/workflows/cycle-b.yml")
		if err.Line != want {
			t.Errorf("error should be at line %d but got line %d: %v", want, err.Line, err)
		}
		checkErrorMessage(t, err, []string{
			"cannot be checked",
			"the call chain forms a cycle",
			"./.github/workflows/cycle-a.yml",
			"./.github/workflows/cycle-b.yml",
		})
	})

	t.Run("workflow reference with expression is unverifiable", func(t *testing.T) {
		errs := lintFileWithReusablePerms(t, proj, dir, cfg, ".github/workflows/expr.yml")
		if len(errs) != 1 {
			t.Fatalf("one error should be reported but got: %v", errs)
		}
		checkErrorMessage(t, errs[0], []string{
			"cannot be checked",
			"contains an expression",
		})
	})
}

// TestRuleReusableWorkflowPermissionsPerChainDiagnostics tests that two call chains reaching
// the same shared step with different permissions are diagnosed independently, and that
// identical failures reached via multiple calls in one chain are not repeated.
func TestRuleReusableWorkflowPermissionsPerChainDiagnostics(t *testing.T) {
	twoCalls := `on: push

permissions:
  contents: write

jobs:
  ok-call:
    uses: ./.github/workflows/shared.yml
  restricted-call:
    permissions:
      contents: read
    uses: ./.github/workflows/shared.yml
`
	diamondMid := `on:
  workflow_call:

jobs:
  first:
    uses: ./.github/workflows/shared.yml
  second:
    uses: ./.github/workflows/shared.yml
`
	diamondRoot := `on: push

permissions:
  contents: read

jobs:
  call:
    uses: ./.github/workflows/diamond-mid.yml
`
	files := map[string]string{
		".github/workflows/two-calls.yml":    twoCalls,
		".github/workflows/diamond-mid.yml":  diamondMid,
		".github/workflows/diamond-root.yml": diamondRoot,
	}
	for k, v := range reusableWorkflowsForPermTest {
		files[k] = v
	}
	proj, dir := writeWorkflowFiles(t, files)
	cfg := reusablePermsTestConfig()

	t.Run("each chain is diagnosed at its own call", func(t *testing.T) {
		errs := lintFileWithReusablePerms(t, proj, dir, cfg, ".github/workflows/two-calls.yml")
		if len(errs) != 1 {
			t.Fatalf("one error should be reported but got: %v", errs)
		}
		err := errs[0]
		want := lineOfAfter(t, twoCalls, "restricted-call:", "permissions:")
		if err.Line != want {
			t.Errorf("error should be at line %d but got line %d: %v", want, err.Line, err)
		}
		checkErrorMessage(t, err, []string{
			`first restricted by permissions of job "restricted-call" at line`,
		})
	})

	t.Run("identical failure via multiple calls in one chain is not repeated", func(t *testing.T) {
		// The shared workflow is called twice through the two jobs in diamond-mid.yml. Both
		// chains fail in the same way at the same step so the failure is reported only once.
		errs := lintFileWithReusablePerms(t, proj, dir, cfg, ".github/workflows/diamond-root.yml")
		if len(errs) != 1 {
			t.Fatalf("one error should be reported but got: %v", errs)
		}
		err := errs[0]
		want := lineOf(t, diamondRoot, "permissions:")
		if err.Line != want {
			t.Errorf("error should be at line %d but got line %d: %v", want, err.Line, err)
		}
	})
}

// TestRuleReusableWorkflowPermissionsReadAllWriteAll tests that "read-all" and "write-all"
// permissions are expanded to all the scopes along the call chain.
func TestRuleReusableWorkflowPermissionsReadAllWriteAll(t *testing.T) {
	readAll := `on: push

permissions: read-all

jobs:
  call:
    uses: ./.github/workflows/shared.yml
`
	writeAll := `on: push

permissions: write-all

jobs:
  call:
    uses: ./.github/workflows/shared.yml
`
	files := map[string]string{
		".github/workflows/read-all.yml":  readAll,
		".github/workflows/write-all.yml": writeAll,
	}
	for k, v := range reusableWorkflowsForPermTest {
		files[k] = v
	}
	proj, dir := writeWorkflowFiles(t, files)
	cfg := reusablePermsTestConfig()

	t.Run("read-all does not grant write", func(t *testing.T) {
		errs := lintFileWithReusablePerms(t, proj, dir, cfg, ".github/workflows/read-all.yml")
		if len(errs) != 1 {
			t.Fatalf("one error should be reported but got: %v", errs)
		}
		err := errs[0]
		if want := lineOf(t, readAll, "permissions: read-all"); err.Line != want {
			t.Errorf("error should be at line %d but got line %d: %v", want, err.Line, err)
		}
		checkErrorMessage(t, err, []string{`grants at most "contents: read"`})
	})

	t.Run("write-all grants write", func(t *testing.T) {
		errs := lintFileWithReusablePerms(t, proj, dir, cfg, ".github/workflows/write-all.yml")
		if len(errs) != 0 {
			t.Fatalf("no error should be reported but got: %v", errs)
		}
	})
}

// TestRuleReusableWorkflowPermissionsExistingPermissionsRulePreserved tests that the existing
// "permissions" rule still reports invalid permission values and that the new rule stays
// conservative for such values.
func TestRuleReusableWorkflowPermissionsExistingPermissionsRulePreserved(t *testing.T) {
	bad := `on: push

permissions:
  contents: weird

jobs:
  call:
    uses: ./.github/workflows/shared.yml
`
	files := map[string]string{
		".github/workflows/bad.yml": bad,
	}
	for k, v := range reusableWorkflowsForPermTest {
		files[k] = v
	}
	proj, dir := writeWorkflowFiles(t, files)

	opts := &LinterOptions{
		WorkingDir:                  dir,
		ReusableWorkflowPermissions: reusablePermsTestConfig(),
	}
	l, err := NewLinter(io.Discard, opts)
	if err != nil {
		t.Fatal(err)
	}
	errs, err := l.LintFiles([]string{filepath.Join(dir, ".github", "workflows", "bad.yml")}, proj)
	if err != nil {
		t.Fatal(err)
	}

	var syntaxErrs, chainErrs []*Error
	for _, e := range errs {
		switch e.Kind {
		case "permissions":
			syntaxErrs = append(syntaxErrs, e)
		case "reusable-workflow-permissions":
			chainErrs = append(chainErrs, e)
		}
	}

	if len(syntaxErrs) != 1 {
		t.Fatalf("one syntax error should be reported by the permissions rule but got: %v", syntaxErrs)
	}
	checkErrorMessage(t, syntaxErrs[0], []string{
		`"weird" is invalid as permission of scope "contents"`,
	})
	if want := lineOf(t, bad, "weird"); syntaxErrs[0].Line != want {
		t.Errorf("syntax error should be at line %d but got line %d", want, syntaxErrs[0].Line)
	}

	if len(chainErrs) != 1 {
		t.Fatalf("one error should be reported by the reusable-workflow-permissions rule but got: %v", chainErrs)
	}
	checkErrorMessage(t, chainErrs[0], []string{
		`grants at most "contents: none"`,
	})
}

// TestRuleReusableWorkflowPermissionsDisabledByDefault tests that the rule does not run
// unless it is enabled via LinterOptions.
func TestRuleReusableWorkflowPermissionsDisabledByDefault(t *testing.T) {
	proj, dir := writeWorkflowFiles(t, reusableWorkflowsForPermTest)

	l, err := NewLinter(io.Discard, &LinterOptions{WorkingDir: dir})
	if err != nil {
		t.Fatal(err)
	}
	errs, err := l.LintFiles([]string{filepath.Join(dir, ".github", "workflows", "release-restricted.yml")}, proj)
	if err != nil {
		t.Fatal(err)
	}
	for _, e := range errs {
		if e.Kind == "reusable-workflow-permissions" {
			t.Fatalf("the rule must be disabled by default but got: %v", e)
		}
	}
}

// TestRuleReusableWorkflowPermissionsNormalizeSpec tests the normalization of local reusable
// workflow specs.
func TestRuleReusableWorkflowPermissionsNormalizeSpec(t *testing.T) {
	tests := []struct {
		input string
		want  string
	}{
		{"./.github/workflows/release.yml", "./.github/workflows/release.yml"},
		{".github/workflows/release.yml", "./.github/workflows/release.yml"},
		{"././.github/workflows/release.yml", "./.github/workflows/release.yml"},
		{"./.github//workflows/./release.yml", "./.github/workflows/release.yml"},
	}
	for _, tc := range tests {
		t.Run(tc.input, func(t *testing.T) {
			if have := normalizeLocalWorkflowSpec(tc.input); have != tc.want {
				t.Fatalf("wanted %q but got %q", tc.want, have)
			}
		})
	}
}
