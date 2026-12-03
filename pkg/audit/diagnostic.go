// Copyright 2026 Google LLC All Rights Reserved.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//    http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

// Package audit provides a fully offline cross-check between signed-off
// release approvals and the promotion plans produced by a publisher.
//
// The package is a local verification layer on top of
// github.com/google/go-containerregistry/pkg/name: every repository and
// reference string is normalized and strictly validated with the name API
// before any comparison happens. It never pulls, uploads, or contacts a
// registry.
//
// The security binding for a promotion is the tuple
//
//	(source repository identity, target repository identity, inline digest)
//
// The target tag only selects which applicable approval tag is in play and
// drives report attribution: tags move, and a same-named tag in a different
// repository must never be treated as the same review. Declared repository
// aliases are an explicit, bounded spelling equivalence: an alias may only
// name the same host (DNS case-folded) and namespace path, and an
// inconsistent alias configuration is rejected before the batch is checked.
//
// A batch is all-or-nothing: if any row is unparseable, any approval set is
// contradictory, or any plan fails to match, Verify returns a Report whose
// Diagnostics describe every problem found and whose Promotions are empty.
package audit

import (
	"fmt"
	"sort"
	"strings"
)

// Diagnostic codes returned in Report.Diagnostics and ConfigError.
const (
	// CodeConfigInvalid marks an inconsistent or invalid alias configuration.
	CodeConfigInvalid = "config_invalid"

	// CodeApprovalIDMissing marks an approval without its original ID.
	CodeApprovalIDMissing = "approval_id_missing"
	// CodeDuplicateApprovalID marks the same approval ID used with
	// conflicting content.
	CodeDuplicateApprovalID = "duplicate_approval_id"
	// CodeApprovalRepoInvalid marks an approval source/target repository that
	// fails name strict validation.
	CodeApprovalRepoInvalid = "approval_repository_invalid"
	// CodeApprovalDigestInvalid marks an approval digest that is not a valid
	// digest.
	CodeApprovalDigestInvalid = "approval_digest_invalid"
	// CodeApprovalTagInvalid marks an approved target tag that is not a valid
	// tag.
	CodeApprovalTagInvalid = "approval_tag_invalid"
	// CodeApprovalNoTags marks an approval that declares no applicable target
	// tags.
	CodeApprovalNoTags = "approval_no_target_tags"

	// CodePlanIDMissing marks a promotion plan without the caller plan ID.
	CodePlanIDMissing = "plan_id_missing"
	// CodeDuplicatePlanID marks repeated caller plan IDs.
	CodeDuplicatePlanID = "duplicate_plan_id"
	// CodePlanTargetInvalid marks a target reference that is not a strictly
	// valid repository:tag reference with an explicit tag.
	CodePlanTargetInvalid = "plan_target_invalid"
	// CodePlanSourceInvalid marks a source reference that fails name parsing.
	CodePlanSourceInvalid = "plan_source_invalid"
	// CodePlanDigestInvalid marks the inline artifact digest that is invalid.
	CodePlanDigestInvalid = "plan_digest_invalid"
	// CodeSourceDigestMismatch marks a source reference carrying a digest that
	// differs from the digest supplied inline with the artifact.
	CodeSourceDigestMismatch = "source_digest_mismatch"

	// CodeConflictingApprovals marks contradictory approvals for the same
	// target repository and tag (for example two different approved digests).
	CodeConflictingApprovals = "conflicting_approvals"
	// CodeNoApproval marks a plan whose source/target repository identity pair
	// is not covered by any approval.
	CodeNoApproval = "no_matching_approval"
	// CodeTagNotApproved marks a plan target tag that is not among the tags
	// applicable to the matching approval(s).
	CodeTagNotApproved = "target_tag_not_approved"
	// CodeDigestMismatch marks a plan whose inline digest differs from the
	// digest recorded by the matching approval.
	CodeDigestMismatch = "digest_mismatch"
)

// Diagnostic is a single batch finding. It is safe to serialize as JSON.
type Diagnostic struct {
	// Code is the stable machine-readable finding code (see the Code* constants).
	Code string `json:"code"`
	// Message is a human-readable description.
	Message string `json:"message"`
	// ApprovalID is the original approval ID implicated, when the finding is
	// scoped to one approval row.
	ApprovalID string `json:"approval_id,omitempty"`
	// PlanID is the caller plan ID implicated, when the finding is scoped to
	// one plan row.
	PlanID string `json:"plan_id,omitempty"`
	// Details carries structured, code-specific values (normalized identities,
	// digests, IDs, ...).
	Details map[string]string `json:"details,omitempty"`
}

func (d Diagnostic) String() string {
	var b strings.Builder
	fmt.Fprintf(&b, "[%s]", d.Code)
	if d.ApprovalID != "" {
		fmt.Fprintf(&b, " approval=%q", d.ApprovalID)
	}
	if d.PlanID != "" {
		fmt.Fprintf(&b, " plan=%q", d.PlanID)
	}
	fmt.Fprintf(&b, " %s", d.Message)
	return b.String()
}

// Report is the outcome of checking one batch. When Accepted is false,
// Promotions is always empty: a rejected batch never yields deliverables.
type Report struct {
	// Accepted reports whether every plan in the batch was verified against
	// consistent approvals.
	Accepted bool `json:"accepted"`
	// Promotions are the verified plans in a stable canonical order, with
	// normalized identities and the original IDs preserved.
	Promotions []Promotion `json:"promotions"`
	// Diagnostics collects every problem found across the whole batch, in a
	// stable order.
	Diagnostics []Diagnostic `json:"diagnostics"`
}

// Err returns a *ReportError summarizing the diagnostics when the batch was
// rejected, or nil when the report was accepted.
func (r *Report) Err() error {
	if r == nil || len(r.Diagnostics) == 0 {
		return nil
	}
	return &ReportError{Diagnostics: append([]Diagnostic(nil), r.Diagnostics...)}
}

// ReportError bundles all diagnostics of a rejected batch.
type ReportError struct {
	Diagnostics []Diagnostic
}

func (e *ReportError) Error() string {
	var b strings.Builder
	fmt.Fprintf(&b, "audit check rejected batch with %d diagnostic(s):", len(e.Diagnostics))
	for _, d := range e.Diagnostics {
		fmt.Fprintf(&b, "\n  - %s", d.String())
	}
	return b.String()
}

// ConfigError is returned by Verify (and ValidateConfig) when the alias
// configuration itself is not self-consistent. Checking rows never starts
// until the configuration validates.
type ConfigError struct {
	Diagnostics []Diagnostic
}

func (e *ConfigError) Error() string {
	var b strings.Builder
	fmt.Fprintf(&b, "invalid audit alias configuration with %d diagnostic(s):", len(e.Diagnostics))
	for _, d := range e.Diagnostics {
		fmt.Fprintf(&b, "\n  - %s", d.String())
	}
	return b.String()
}

// sortDiagnostics returns a deterministically ordered copy of ds.
func sortDiagnostics(ds []Diagnostic) []Diagnostic {
	out := append([]Diagnostic(nil), ds...)
	sort.SliceStable(out, func(i, j int) bool {
		a, b := out[i], out[j]
		for _, cmp := range []func() int{
			func() int { return strings.Compare(a.Code, b.Code) },
			func() int { return strings.Compare(a.PlanID, b.PlanID) },
			func() int { return strings.Compare(a.ApprovalID, b.ApprovalID) },
			func() int { return strings.Compare(a.Message, b.Message) },
		} {
			if c := cmp(); c != 0 {
				return c < 0
			}
		}
		return false
	})
	return out
}

func sortedUniqueStrings(in []string) []string {
	seen := make(map[string]struct{}, len(in))
	out := make([]string, 0, len(in))
	for _, s := range in {
		if _, ok := seen[s]; ok {
			continue
		}
		seen[s] = struct{}{}
		out = append(out, s)
	}
	sort.Strings(out)
	return out
}

func appendUnique(set []string, v string) []string {
	for _, s := range set {
		if s == v {
			return set
		}
	}
	return append(set, v)
}

func containsString(list []string, want string) bool {
	for _, s := range list {
		if s == want {
			return true
		}
	}
	return false
}
