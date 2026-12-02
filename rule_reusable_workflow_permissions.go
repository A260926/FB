package actionlint

import (
	"fmt"
	"maps"
	"os"
	"path"
	"path/filepath"
	"slices"
	"strings"
)

// permAccess is an access level granted to a single permission scope.
type permAccess int

const (
	permAccessNone permAccess = iota
	permAccessRead
	permAccessWrite
)

func parsePermAccess(s string) (permAccess, bool) {
	switch s {
	case "none":
		return permAccessNone, true
	case "read":
		return permAccessRead, true
	case "write":
		return permAccessWrite, true
	default:
		return permAccessNone, false
	}
}

func (a permAccess) String() string {
	switch a {
	case permAccessRead:
		return "read"
	case permAccessWrite:
		return "write"
	default:
		return "none"
	}
}

// StepPermissionRequirement is a static permission requirement for a single job (a release
// step) in a local reusable workflow file. The requirement is verified against the permissions
// which are actually available to the job along each local workflow call chain reaching it.
type StepPermissionRequirement struct {
	// Workflow is a local reusable workflow file as written at "jobs.<job_id>.uses", for
	// example "./.github/workflows/release.yml". The path is relative to the repository root
	// and a leading "./" may be omitted.
	Workflow string
	// Job is an ID of the job in the workflow which requires the permissions. Job IDs are
	// case-insensitive.
	Job string
	// Permissions is a map from a permission scope name to the minimum access level required
	// by the job. Each value must be "read" or "write". Scopes unknown to actionlint and
	// invalid access levels are ignored.
	Permissions map[string]string
}

// ReusableWorkflowPermissionsConfig is a configuration for the "reusable-workflow-permissions"
// rule. The rule is disabled unless this configuration is set to LinterOptions.
type ReusableWorkflowPermissionsConfig struct {
	// DefaultPermissions is the permission set assumed for a root workflow which omits the
	// top-level "permissions:" block, for example the default GITHUB_TOKEN permissions of the
	// repository. Each value must be "read", "write" or "none". Scopes which are not listed
	// here are treated as "none". Note that an omitted "permissions:" block is different from
	// an explicit empty "permissions: {}" block; the latter always drops all the permissions.
	DefaultPermissions map[string]string
	// Requirements is a set of static permission requirements for local release steps. Each
	// requirement is checked against the permissions available along every local call chain
	// which reaches the step.
	Requirements []StepPermissionRequirement
}

// permConstraint is a single permissions block applied along a workflow call chain. A block
// fixes the access level of every known permission scope; scopes which are not listed in the
// block are set to "none" as GitHub Actions does.
type permConstraint struct {
	// desc is a human-readable description of where the block is written.
	desc string
	// pos is a position of the "permissions:" key in source. It is nil when the constraint
	// comes from the configured default permissions.
	pos *Pos
	// file is a reusable workflow spec the block belongs to. An empty string means the
	// workflow file which is being linted (the root of the call chain).
	file string
	// level is a map from a permission scope name to the access level enforced by this block.
	level map[string]permAccess
}

// newConstraintFromPermissions creates a permConstraint from a "permissions:" section in a
// workflow file. The desc and file parameters describe where the section is written.
func newConstraintFromPermissions(p *Permissions, desc, file string) *permConstraint {
	level := make(map[string]permAccess, len(allPermissionScopes))
	for s := range allPermissionScopes {
		level[s] = permAccessNone
	}
	if p.All != nil {
		a := permAccessNone
		switch p.All.Value {
		case "read-all":
			a = permAccessRead
		case "write-all":
			a = permAccessWrite
		}
		// Invalid values such as "permissions: foo" are reported by the "permissions" rule.
		// Treat them as "none" here so that this rule stays conservative.
		for s := range level {
			level[s] = a
		}
	} else {
		for n, sc := range p.Scopes {
			if _, ok := allPermissionScopes[n]; !ok {
				continue // Unknown scope names are reported by the "permissions" rule
			}
			a, ok := parsePermAccess(sc.Value.Value)
			if !ok {
				a = permAccessNone // Invalid values are reported by the "permissions" rule
			}
			level[n] = a
		}
	}
	return &permConstraint{desc: desc, pos: p.Pos, file: file, level: level}
}

// newDefaultConstraint creates a permConstraint from the configured default permissions. The
// constraint has no source position since it does not come from a workflow file.
func newDefaultConstraint(defaults map[string]permAccess) *permConstraint {
	level := make(map[string]permAccess, len(allPermissionScopes))
	for s := range allPermissionScopes {
		level[s] = permAccessNone
	}
	for s, a := range defaults {
		if _, ok := allPermissionScopes[s]; ok {
			level[s] = a
		}
	}
	return &permConstraint{
		desc:  "the configured default permissions",
		level: level,
	}
}

// permChain is a set of permission constraints applied along one workflow call chain. It
// tracks the known upper bound of each permission scope. Downstream workflows can only use
// the access levels which every constraint along the chain allows.
type permChain struct {
	cons  []*permConstraint
	bound map[string]permAccess
}

func newPermChain() *permChain {
	return &permChain{bound: map[string]permAccess{}}
}

// apply returns a new chain which is narrowed by the given constraint. The receiver is not
// modified so that sibling call chains keep their own bounds.
func (c *permChain) apply(con *permConstraint) *permChain {
	bound := make(map[string]permAccess, len(c.bound)+len(con.level))
	maps.Copy(bound, c.bound)
	for s, l := range con.level {
		if cur, ok := bound[s]; !ok || l < cur {
			bound[s] = l
		}
	}
	cons := make([]*permConstraint, len(c.cons)+1)
	copy(cons, c.cons)
	cons[len(c.cons)] = con
	return &permChain{cons: cons, bound: bound}
}

// access returns the upper bound of the given scope along the chain. Scopes which no
// constraint covers are treated as "none".
func (c *permChain) access(scope string) permAccess {
	if l, ok := c.bound[scope]; ok {
		return l
	}
	return permAccessNone
}

// earliestRestriction returns the first constraint on the chain which dropped the given scope
// below the required access level, or nil when no constraint is responsible for it.
func (c *permChain) earliestRestriction(scope string, req permAccess) *permConstraint {
	for _, con := range c.cons {
		if l, ok := con.level[scope]; ok && l < req {
			return con
		}
	}
	return nil
}

// workflowCallFrame is a workflow file reached while walking a local workflow call chain.
type workflowCallFrame struct {
	// spec is a normalized "./..." spec of this workflow file. It is empty when the spec of
	// the root workflow file could not be determined.
	spec string
	// w is the parsed workflow.
	w *Workflow
	// chain is the permission chain state at the entrance of this workflow.
	chain *permChain
	// onPath is a set of workflow specs on the current call path including this frame. It is
	// used to detect call cycles.
	onPath map[string]bool
	// path is an ordered list of workflow specs on the current call path for error messages.
	path []string
	// entryPos is a position in the linted workflow file where this call chain left the
	// linted file. It is nil only for the root workflow file.
	entryPos *Pos
}

// isRoot returns true when this frame is the workflow file being linted.
func (f *workflowCallFrame) isRoot() bool {
	return f.entryPos == nil
}

// constraintFile returns the file name stored in permission constraints created in this
// frame. Constraints in the linted workflow file get an empty file name so that error
// positions can point at them directly.
func (f *workflowCallFrame) constraintFile() string {
	if f.isRoot() {
		return ""
	}
	return f.spec
}

// normalizeLocalWorkflowSpec normalizes a local reusable workflow reference so that the same
// workflow file is always represented by the same spec string.
func normalizeLocalWorkflowSpec(s string) string {
	s = filepath.ToSlash(strings.TrimSpace(s))
	s = strings.TrimPrefix(s, "./")
	return "./" + path.Clean(s)
}

// RuleReusableWorkflowPermissions is a rule checker to verify that the permissions statically
// required by jobs in local reusable workflows are available along every local workflow call
// chain which reaches them. For each local call relation, the rule tracks the known upper
// bound of each permission scope; a downstream workflow can only use the access levels which
// every "permissions:" block along the call chain allows. An omitted "permissions:" block
// inherits the permissions from the caller (the configured default permissions are used at
// the root workflow) while an explicit empty "permissions: {}" block drops all permissions.
//
// This rule only reads local workflow files. It never loads remote reusable workflows nor
// executes actions. External workflow references, unreadable files, and call cycles are
// reported as unverifiable with their positions, and the remaining independent call chains
// are still checked.
//
// The rule is disabled by default. Set a ReusableWorkflowPermissionsConfig to
// LinterOptions.ReusableWorkflowPermissions to enable it.
type RuleReusableWorkflowPermissions struct {
	RuleBase
	proj         *Project
	cwd          string
	workflowPath string
	defaults     map[string]permAccess
	requirements map[string]map[string]map[string]permAccess
	reported     map[string]struct{}
}

// NewRuleReusableWorkflowPermissions creates a new RuleReusableWorkflowPermissions instance.
// The proj parameter is used to resolve local reusable workflow references and may be nil
// (local references are reported as unverifiable in that case). The cwd parameter is the
// current working directory as an absolute path. The workflowPath parameter is a file path to
// the workflow file being linted. The cfg parameter configures the default permissions of
// root workflows and the permission requirements of local release steps.
func NewRuleReusableWorkflowPermissions(proj *Project, cwd, workflowPath string, cfg *ReusableWorkflowPermissionsConfig) *RuleReusableWorkflowPermissions {
	defaults := make(map[string]permAccess, len(cfg.DefaultPermissions))
	for s, v := range cfg.DefaultPermissions {
		vs, ok := allPermissionScopes[s]
		if !ok || !slices.Contains(vs, v) {
			continue
		}
		if a, ok := parsePermAccess(v); ok {
			defaults[s] = a
		}
	}

	reqs := make(map[string]map[string]map[string]permAccess, len(cfg.Requirements))
	for _, r := range cfg.Requirements {
		spec := normalizeLocalWorkflowSpec(r.Workflow)
		job := strings.ToLower(r.Job)
		for s, v := range r.Permissions {
			vs, ok := allPermissionScopes[s]
			if !ok || !slices.Contains(vs, v) {
				continue
			}
			a, ok := parsePermAccess(v)
			if !ok || a == permAccessNone {
				// Requiring "none" access is meaningless
				continue
			}
			m, ok := reqs[spec]
			if !ok {
				m = map[string]map[string]permAccess{}
				reqs[spec] = m
			}
			j, ok := m[job]
			if !ok {
				j = map[string]permAccess{}
				m[job] = j
			}
			if cur, ok := j[s]; !ok || a > cur {
				j[s] = a
			}
		}
	}

	return &RuleReusableWorkflowPermissions{
		RuleBase: RuleBase{
			name: "reusable-workflow-permissions",
			desc: "Checks that permissions required by jobs in local reusable workflows are granted along the workflow call chain",
		},
		proj:         proj,
		cwd:          cwd,
		workflowPath: workflowPath,
		defaults:     defaults,
		requirements: reqs,
		reported:     map[string]struct{}{},
	}
}

// VisitWorkflowPre is callback when visiting Workflow node before visiting its children.
func (rule *RuleReusableWorkflowPermissions) VisitWorkflowPre(n *Workflow) error {
	spec := rule.rootSpec()

	chain := newPermChain()
	if n.Permissions != nil {
		chain = chain.apply(newConstraintFromPermissions(n.Permissions, "workflow-level permissions", ""))
	} else {
		// An omitted "permissions:" block at the root workflow means the default token
		// permissions of the repository, which are given by the caller of this check.
		chain = chain.apply(newDefaultConstraint(rule.defaults))
	}

	onPath := map[string]bool{}
	p := []string{rule.workflowPath}
	if spec != "" {
		onPath[spec] = true
		p[0] = spec
	}

	rule.walk(&workflowCallFrame{
		spec:   spec,
		w:      n,
		chain:  chain,
		onPath: onPath,
		path:   p,
	})
	return nil
}

// rootSpec returns a normalized "./..." spec of the linted workflow file, or an empty string
// when the file is not located under the project root directory.
func (rule *RuleReusableWorkflowPermissions) rootSpec() string {
	if rule.proj == nil || rule.workflowPath == "" {
		return ""
	}
	p := rule.workflowPath
	if !filepath.IsAbs(p) {
		p = filepath.Join(rule.cwd, p)
	}
	rel, err := filepath.Rel(rule.proj.RootDir(), p)
	if err != nil || rel == ".." || strings.HasPrefix(rel, ".."+string(filepath.Separator)) {
		return ""
	}
	return "./" + filepath.ToSlash(rel)
}

// walk visits all jobs in the workflow of the given frame, checks the permission requirements
// of the jobs, and recursively follows local reusable workflow calls.
func (rule *RuleReusableWorkflowPermissions) walk(frame *workflowCallFrame) {
	jobs := make([]*Job, 0, len(frame.w.Jobs))
	for _, j := range frame.w.Jobs {
		jobs = append(jobs, j)
	}
	slices.SortFunc(jobs, func(a, b *Job) int {
		return strings.Compare(jobIDString(a), jobIDString(b))
	})

	for _, job := range jobs {
		rule.checkJobRequirements(frame, job)

		call := job.WorkflowCall
		if call == nil || call.Uses == nil || call.Uses.Value == "" {
			continue
		}
		uses := call.Uses

		chain := frame.chain
		if job.Permissions != nil {
			chain = chain.apply(newConstraintFromPermissions(job.Permissions, rule.jobPermissionsDesc(frame, job), frame.constraintFile()))
		}

		if uses.ContainsExpression() {
			rule.reportUnverifiable(frame, job, uses, fmt.Sprintf("the workflow reference %q contains an expression so the called workflow cannot be determined statically", uses.Value))
			continue
		}
		if !strings.HasPrefix(uses.Value, "./") {
			if isWorkflowCallUsesRepoFormat(uses.Value) {
				rule.reportUnverifiable(frame, job, uses, fmt.Sprintf("reusable workflow %q is not local to this repository", uses.Value))
			}
			// An invalid "uses:" format is reported by the "workflow-call" rule
			continue
		}
		if !isWorkflowCallUsesLocalFormat(uses.Value) {
			// An invalid local workflow reference such as "./foo.yml@bar" is reported by
			// the "workflow-call" rule
			continue
		}

		spec := normalizeLocalWorkflowSpec(uses.Value)
		if frame.onPath[spec] {
			p := append(slices.Clone(frame.path), spec)
			rule.reportUnverifiable(frame, job, uses, fmt.Sprintf("the call chain forms a cycle: %s", strings.Join(p, " -> ")))
			continue
		}
		if rule.proj == nil {
			rule.reportUnverifiable(frame, job, uses, "no project was found so local reusable workflow files cannot be read")
			continue
		}

		file := filepath.Join(rule.proj.RootDir(), filepath.FromSlash(spec))
		src, err := os.ReadFile(file)
		if err != nil {
			rule.reportUnverifiable(frame, job, uses, fmt.Sprintf("could not read the reusable workflow file: %s", err))
			continue
		}
		w, _ := Parse(src)
		if w == nil {
			rule.reportUnverifiable(frame, job, uses, "could not parse the reusable workflow file")
			continue
		}

		calleeChain := chain
		if w.Permissions != nil {
			calleeChain = calleeChain.apply(newConstraintFromPermissions(w.Permissions, fmt.Sprintf("workflow-level permissions of %q", spec), spec))
		}

		onPath := make(map[string]bool, len(frame.onPath)+1)
		maps.Copy(onPath, frame.onPath)
		onPath[spec] = true

		entry := frame.entryPos
		if entry == nil {
			entry = uses.Pos
		}

		rule.walk(&workflowCallFrame{
			spec:     spec,
			w:        w,
			chain:    calleeChain,
			onPath:   onPath,
			path:     append(slices.Clone(frame.path), spec),
			entryPos: entry,
		})
	}
}

// checkJobRequirements checks the static permission requirements configured for the given job
// against the permissions available to the job along the current call chain.
func (rule *RuleReusableWorkflowPermissions) checkJobRequirements(frame *workflowCallFrame, job *Job) {
	if job.ID == nil {
		return
	}
	jobs, ok := rule.requirements[frame.spec]
	if !ok {
		return
	}
	scopes, ok := jobs[strings.ToLower(job.ID.Value)]
	if !ok {
		return
	}

	chain := frame.chain
	if job.Permissions != nil {
		chain = chain.apply(newConstraintFromPermissions(job.Permissions, rule.jobPermissionsDesc(frame, job), frame.constraintFile()))
	}

	for _, scope := range slices.Sorted(maps.Keys(scopes)) {
		req := scopes[scope]
		if have := chain.access(scope); have < req {
			rule.reportInsufficient(frame, job, scope, req, have, chain.earliestRestriction(scope, req))
		}
	}
}

// reportInsufficient reports that the permission required by the job is not available along
// the current call chain. The error is positioned at the earliest "permissions:" block which
// made the scope unavailable when the block is in the linted workflow file. Otherwise it is
// positioned at the job or at the call which entered the called workflow files, and the
// position of the block is included in the error message instead.
func (rule *RuleReusableWorkflowPermissions) reportInsufficient(frame *workflowCallFrame, job *Job, scope string, req, have permAccess, culprit *permConstraint) {
	step := fmt.Sprintf("job %q in this workflow", job.ID.Value)
	if !frame.isRoot() {
		step = fmt.Sprintf("job %q in %q", job.ID.Value, frame.spec)
	}

	var where string
	pos := frame.entryPos
	switch {
	case culprit == nil:
		where = "the scope is not granted by any permissions block along the call chain"
	case culprit.pos == nil:
		where = fmt.Sprintf("first restricted by %s", culprit.desc)
	case culprit.file == "":
		where = fmt.Sprintf("first restricted by %s at line %d of this workflow", culprit.desc, culprit.pos.Line)
		pos = culprit.pos
	default:
		where = fmt.Sprintf("first restricted by %s at line %d", culprit.desc, culprit.pos.Line)
	}
	if pos == nil {
		pos = job.ID.Pos
	}

	msg := fmt.Sprintf(
		"%s requires permission \"%s: %s\" but the call chain grants at most \"%s: %s\" (%s)",
		step,
		scope,
		req,
		scope,
		have,
		where,
	)

	key := fmt.Sprintf("%d:%d:%s", pos.Line, pos.Col, msg)
	if _, ok := rule.reported[key]; ok {
		return // Do not report the same failure twice on the same call chain
	}
	rule.reported[key] = struct{}{}

	rule.Error(pos, msg)
	rule.Debug("Permission requirement failed: %s", msg)
}

// reportUnverifiable reports that the permission requirements of the jobs in the called
// workflow cannot be verified. The error is positioned at the "uses:" position when the call
// is in the linted workflow file, or at the call which entered the called workflow files.
func (rule *RuleReusableWorkflowPermissions) reportUnverifiable(frame *workflowCallFrame, job *Job, uses *String, reason string) {
	caller := fmt.Sprintf("job %q in this workflow", jobIDString(job))
	pos := uses.Pos
	if !frame.isRoot() {
		caller = fmt.Sprintf("job %q in %q", jobIDString(job), frame.spec)
		pos = frame.entryPos
	}

	msg := fmt.Sprintf(
		"permissions required by jobs in reusable workflow %q called by %s cannot be checked: %s",
		uses.Value,
		caller,
		reason,
	)

	key := fmt.Sprintf("%d:%d:%s", pos.Line, pos.Col, msg)
	if _, ok := rule.reported[key]; ok {
		return
	}
	rule.reported[key] = struct{}{}

	rule.Error(pos, msg)
	rule.Debug("Permission requirements are unverifiable: %s", msg)
}

// jobPermissionsDesc returns a description of the "permissions:" block of the job for error
// messages.
func (rule *RuleReusableWorkflowPermissions) jobPermissionsDesc(frame *workflowCallFrame, job *Job) string {
	if frame.isRoot() {
		return fmt.Sprintf("permissions of job %q", jobIDString(job))
	}
	return fmt.Sprintf("permissions of job %q in %q", jobIDString(job), frame.spec)
}

func jobIDString(j *Job) string {
	if j.ID == nil {
		return ""
	}
	return j.ID.Value
}
