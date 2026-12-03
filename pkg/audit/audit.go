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

package audit

import (
	"fmt"
	"sort"
	"strings"

	"github.com/google/go-containerregistry/pkg/name"
	"github.com/opencontainers/go-digest"
)

// Approval is one row of the offline review system's approval list.
//
// It records the source and target repository identities that were reviewed,
// the digest that was actually audited, and the target tags the approval
// applies to. The approval ID is preserved verbatim in every report.
type Approval struct {
	// ID is the original approval identifier.
	ID string `json:"id"`
	// SourceRepo is the approved source repository (strict repository string).
	SourceRepo string `json:"source_repo"`
	// TargetRepo is the approved target repository (strict repository string).
	TargetRepo string `json:"target_repo"`
	// Digest is the audited image digest, e.g. "sha256:<64 hex chars>".
	Digest string `json:"digest"`
	// TargetTags are the applicable target tags. Tag text drives selection and
	// report attribution only; the trust binding is repository identity +
	// digest.
	TargetTags []string `json:"target_tags"`
}

// Plan is one row of the publisher's planned-import record.
type Plan struct {
	// ID is the caller's plan identifier, preserved verbatim in the output.
	ID string `json:"id"`
	// SourceRef is the source reference (repository with optional :tag and/or
	// @digest), parsed with strict name validation.
	SourceRef string `json:"source_ref"`
	// TargetRef is the target reference and MUST carry an explicit :tag.
	TargetRef string `json:"target_ref"`
	// Digest is the digest provided inline together with the artifact.
	Digest string `json:"digest"`
}

// Promotion is a verified plan in the stable output. All identity fields are
// normalized through the name API and the configured aliases.
type Promotion struct {
	// PlanID is the original caller plan ID.
	PlanID string `json:"plan_id"`
	// ApprovalIDs are the original approval IDs that authorize the promotion,
	// sorted and de-duplicated.
	ApprovalIDs []string `json:"approval_ids"`
	// Source is the normalized resolved source repository identity.
	Source string `json:"source"`
	// Target is the normalized resolved target repository identity.
	Target string `json:"target"`
	// TargetTag is the plan's exact (case-sensitive) target tag.
	TargetTag string `json:"target_tag"`
	// Digest is the canonical inline digest bound to the promotion.
	Digest string `json:"digest"`
	// SourceRef is the normalized source reference as parsed by name.
	SourceRef string `json:"source_ref,omitempty"`
	// TargetRef is the normalized target reference as parsed by name.
	TargetRef string `json:"target_ref,omitempty"`
}

// parsedApproval is a fully validated approval row.
type parsedApproval struct {
	Approval
	source identity
	target identity
	digest string
	tags   []string // de-duplicated, order preserved
}

// parsedPlan is a fully parseable plan row.
type parsedPlan struct {
	Plan
	target        identity
	source        identity
	targetTag     string
	targetRef     string
	sourceRef     string
	digest        string
	sourceDigest  string
	sourceCarried bool
}

// Verify performs the offline batch cross-check.
//
// The alias configuration is validated first; an inconsistent configuration
// returns a *ConfigError and no Report. Otherwise the entire batch is checked
// and every finding is collected into Report.Diagnostics. If any diagnostic
// exists, Report.Accepted is false and Report.Promotions is nil: the batch
// never returns a half-passing deliverable list. On success, Promotions is
// sorted in a stable canonical order and carries normalized identities plus
// the original approval and plan IDs.
//
// Verify only parses strings; it performs no network or registry access.
func Verify(cfg Config, approvals []Approval, plans []Plan) (*Report, error) {
	table, cfgDiags := buildAliasTable(cfg.Aliases)
	if len(cfgDiags) > 0 {
		return nil, &ConfigError{Diagnostics: sortDiagnostics(cfgDiags)}
	}

	var diags []Diagnostic
	parsedApprovals := make([]*parsedApproval, 0, len(approvals))

	// --- Parse and normalize approvals -------------------------------------
	approvalIDSignature := make(map[string]string)

	for i := range approvals {
		a := approvals[i]

		if strings.TrimSpace(a.ID) == "" {
			diags = append(diags, Diagnostic{
				Code:    CodeApprovalIDMissing,
				Message: fmt.Sprintf("approval at index %d is missing its original approval id", i),
			})
		} else {
			sig := approvalSignature(a)
			if prev, ok := approvalIDSignature[a.ID]; ok && prev != sig {
				diags = append(diags, Diagnostic{
					Code:       CodeDuplicateApprovalID,
					ApprovalID: a.ID,
					Message:    fmt.Sprintf("approval id %q is used by rows with conflicting content", a.ID),
				})
			} else {
				approvalIDSignature[a.ID] = sig
			}
		}

		pa := &parsedApproval{Approval: a}
		rowOK := true

		sourceID, err := parseRepository(a.SourceRepo)
		if err != nil {
			diags = append(diags, Diagnostic{
				Code:       CodeApprovalRepoInvalid,
				ApprovalID: a.ID,
				Message:    fmt.Sprintf("approval %q source repository %q failed strict name validation: %v", a.ID, a.SourceRepo, err),
				Details:    map[string]string{"field": "source_repo", "value": a.SourceRepo},
			})
			rowOK = false
		} else {
			pa.source = table.resolve(sourceID)
		}

		targetID, err := parseRepository(a.TargetRepo)
		if err != nil {
			diags = append(diags, Diagnostic{
				Code:       CodeApprovalRepoInvalid,
				ApprovalID: a.ID,
				Message:    fmt.Sprintf("approval %q target repository %q failed strict name validation: %v", a.ID, a.TargetRepo, err),
				Details:    map[string]string{"field": "target_repo", "value": a.TargetRepo},
			})
			rowOK = false
		} else {
			pa.target = table.resolve(targetID)
		}

		approvedDigest, err := digest.Parse(strings.TrimSpace(a.Digest))
		if err != nil {
			diags = append(diags, Diagnostic{
				Code:       CodeApprovalDigestInvalid,
				ApprovalID: a.ID,
				Message:    fmt.Sprintf("approval %q digest %q is invalid: %v", a.ID, a.Digest, err),
				Details:    map[string]string{"value": a.Digest},
			})
			rowOK = false
		} else {
			pa.digest = approvedDigest.String()
		}

		if len(a.TargetTags) == 0 {
			diags = append(diags, Diagnostic{
				Code:       CodeApprovalNoTags,
				ApprovalID: a.ID,
				Message:    fmt.Sprintf("approval %q declares no applicable target tags", a.ID),
			})
			rowOK = false
		} else {
			for _, tag := range a.TargetTags {
				if !validTag(tag) {
					diags = append(diags, Diagnostic{
						Code:       CodeApprovalTagInvalid,
						ApprovalID: a.ID,
						Message:    fmt.Sprintf("approval %q target tag %q is not a valid tag", a.ID, tag),
						Details:    map[string]string{"tag": tag},
					})
					rowOK = false
					continue
				}
				if !containsString(pa.tags, tag) {
					pa.tags = append(pa.tags, tag)
				}
			}
		}

		if rowOK {
			parsedApprovals = append(parsedApprovals, pa)
		}
	}

	// --- Conflict detection over the approval set --------------------------
	// cellKey identifies a target repository + exact (case-sensitive) tag.
	// Each cell maps approved digest -> the approval IDs carrying it.
	type cellKey struct{ target, tag string }
	cells := make(map[cellKey]map[string][]string)
	for _, pa := range parsedApprovals {
		for _, tag := range pa.tags {
			key := cellKey{target: pa.target.canonical(), tag: tag}
			if cells[key] == nil {
				cells[key] = make(map[string][]string)
			}
			cells[key][pa.digest] = appendUnique(cells[key][pa.digest], pa.ID)
		}
	}

	var conflictCells []cellKey
	for key, byDigest := range cells {
		if len(byDigest) > 1 {
			conflictCells = append(conflictCells, key)
		}
	}
	sort.Slice(conflictCells, func(i, j int) bool {
		if conflictCells[i].target != conflictCells[j].target {
			return conflictCells[i].target < conflictCells[j].target
		}
		return conflictCells[i].tag < conflictCells[j].tag
	})
	for _, key := range conflictCells {
		byDigest := cells[key]
		digests := make([]string, 0, len(byDigest))
		for d := range byDigest {
			digests = append(digests, d)
		}
		sort.Strings(digests)
		var approvalIDs []string
		for _, d := range digests {
			approvalIDs = append(approvalIDs, byDigest[d]...)
		}
		approvalIDs = sortedUniqueStrings(approvalIDs)
		diags = append(diags, Diagnostic{
			Code: CodeConflictingApprovals,
			Message: fmt.Sprintf(
				"target repository %q tag %q is associated with %d distinct approved digests (%s) by approvals %s; conflicting approvals make the batch ambiguous and the whole batch must be rejected",
				key.target, key.tag, len(digests), strings.Join(digests, ", "), strings.Join(approvalIDs, ", ")),
			Details: map[string]string{
				"target":       key.target,
				"tag":          key.tag,
				"digests":      strings.Join(digests, ","),
				"approval_ids": strings.Join(approvalIDs, ","),
			},
		})
	}

	// --- Parse and normalize plans -----------------------------------------
	planIDCount := make(map[string]int)
	parsedPlans := make([]*parsedPlan, 0, len(plans))

	for i := range plans {
		p := plans[i]
		pp := &parsedPlan{Plan: p}
		rowOK := true

		if strings.TrimSpace(p.ID) == "" {
			diags = append(diags, Diagnostic{
				Code:    CodePlanIDMissing,
				Message: fmt.Sprintf("plan at index %d is missing its caller plan id", i),
			})
		} else {
			planIDCount[p.ID]++
		}

		// The target must deterministically resolve to an explicit tag under
		// strict validation. A digest-only or bare repository target is rejected.
		tagRef, err := name.NewTag(p.TargetRef, name.StrictValidation)
		if err != nil {
			diags = append(diags, Diagnostic{
				Code:    CodePlanTargetInvalid,
				PlanID:  p.ID,
				Message: fmt.Sprintf("plan %q target reference %q must be a strictly valid repository:tag reference with an explicit tag: %v", p.ID, p.TargetRef, err),
				Details: map[string]string{"value": p.TargetRef},
			})
			rowOK = false
		} else {
			pp.targetTag = tagRef.TagStr()
			pp.target = table.resolve(identityFromRepository(tagRef.Context()))
			pp.targetRef = tagRef.Name()
		}

		// The source may be a tag, a digest, or both; name classifies
		// tag+digest references as digest references.
		sourceRef, err := name.ParseReference(p.SourceRef, name.StrictValidation)
		if err != nil {
			diags = append(diags, Diagnostic{
				Code:    CodePlanSourceInvalid,
				PlanID:  p.ID,
				Message: fmt.Sprintf("plan %q source reference %q failed strict name parsing: %v", p.ID, p.SourceRef, err),
				Details: map[string]string{"value": p.SourceRef},
			})
			rowOK = false
		} else {
			switch ref := sourceRef.(type) {
			case name.Tag:
				pp.source = table.resolve(identityFromRepository(ref.Context()))
				pp.sourceRef = ref.Name()
			case name.Digest:
				pp.source = table.resolve(identityFromRepository(ref.Context()))
				pp.sourceRef = ref.Name()
				if carried, perr := digest.Parse(ref.DigestStr()); perr == nil {
					pp.sourceCarried = true
					pp.sourceDigest = carried.String()
				}
			default:
				diags = append(diags, Diagnostic{
					Code:    CodePlanSourceInvalid,
					PlanID:  p.ID,
					Message: fmt.Sprintf("plan %q source reference %q parsed as unsupported reference type %T", p.ID, p.SourceRef, sourceRef),
				})
				rowOK = false
			}
		}

		inlineDigest, err := digest.Parse(strings.TrimSpace(p.Digest))
		if err != nil {
			diags = append(diags, Diagnostic{
				Code:    CodePlanDigestInvalid,
				PlanID:  p.ID,
				Message: fmt.Sprintf("plan %q inline digest %q is invalid: %v", p.ID, p.Digest, err),
				Details: map[string]string{"value": p.Digest},
			})
			rowOK = false
		} else {
			pp.digest = inlineDigest.String()
		}

		// If the source reference itself carries a digest, it must agree with
		// the digest shipped inline with the artifact.
		if pp.sourceCarried && pp.digest != "" && pp.sourceDigest != pp.digest {
			diags = append(diags, Diagnostic{
				Code:   CodeSourceDigestMismatch,
				PlanID: p.ID,
				Message: fmt.Sprintf("plan %q source reference digest %s does not match the inline artifact digest %s",
					p.ID, pp.sourceDigest, pp.digest),
				Details: map[string]string{
					"source_digest": pp.sourceDigest,
					"inline_digest": pp.digest,
				},
			})
		}

		if rowOK {
			parsedPlans = append(parsedPlans, pp)
		}
	}

	for id, count := range planIDCount {
		if count > 1 {
			diags = append(diags, Diagnostic{
				Code:    CodeDuplicatePlanID,
				PlanID:  id,
				Message: fmt.Sprintf("caller plan id %q appears %d times in the batch; plan ids must be unique", id, count),
			})
		}
	}

	// --- Match plans against approvals -------------------------------------
	var promotions []Promotion
	for _, pp := range parsedPlans {
		var pairApprovals []*parsedApproval
		var tagApprovals []*parsedApproval
		for _, pa := range parsedApprovals {
			// The binding is source identity + target identity. The tag text
			// alone can never establish a match across repositories.
			if pa.source.canonical() != pp.source.canonical() ||
				pa.target.canonical() != pp.target.canonical() {
				continue
			}
			pairApprovals = append(pairApprovals, pa)
			if containsString(pa.tags, pp.targetTag) {
				tagApprovals = append(tagApprovals, pa)
			}
		}

		if len(pairApprovals) == 0 {
			diags = append(diags, Diagnostic{
				Code:   CodeNoApproval,
				PlanID: pp.ID,
				Message: fmt.Sprintf("plan %q has no approval covering source repository %q to target repository %q (target tag %q)",
					pp.ID, pp.source.canonical(), pp.target.canonical(), pp.targetTag),
				Details: map[string]string{
					"source":     pp.source.canonical(),
					"target":     pp.target.canonical(),
					"target_tag": pp.targetTag,
				},
			})
			continue
		}

		if len(tagApprovals) == 0 {
			approvedTags := []string{}
			for _, pa := range pairApprovals {
				approvedTags = append(approvedTags, pa.tags...)
			}
			diags = append(diags, Diagnostic{
				Code:   CodeTagNotApproved,
				PlanID: pp.ID,
				Message: fmt.Sprintf("plan %q target tag %q is not among the approved tags for %q -> %q; approved tags: %s",
					pp.ID, pp.targetTag, pp.source.canonical(), pp.target.canonical(), strings.Join(sortedUniqueStrings(approvedTags), ", ")),
				Details: map[string]string{
					"source":        pp.source.canonical(),
					"target":        pp.target.canonical(),
					"target_tag":    pp.targetTag,
					"approved_tags": strings.Join(sortedUniqueStrings(approvedTags), ","),
				},
			})
			continue
		}

		var authorized []*parsedApproval
		for _, pa := range tagApprovals {
			if pa.digest == pp.digest {
				authorized = append(authorized, pa)
			}
		}
		if len(authorized) == 0 {
			approvedDigests := []string{}
			approvalIDs := []string{}
			for _, pa := range tagApprovals {
				approvedDigests = append(approvedDigests, pa.digest)
				approvalIDs = append(approvalIDs, pa.ID)
			}
			diags = append(diags, Diagnostic{
				Code:   CodeDigestMismatch,
				PlanID: pp.ID,
				Message: fmt.Sprintf("plan %q binds digest %s for target %q tag %q, but the matching approval(s) %s record digest(s) %s",
					pp.ID, pp.digest, pp.target.canonical(), pp.targetTag,
					strings.Join(sortedUniqueStrings(approvalIDs), ", "),
					strings.Join(sortedUniqueStrings(approvedDigests), ", ")),
				Details: map[string]string{
					"target":           pp.target.canonical(),
					"target_tag":       pp.targetTag,
					"plan_digest":      pp.digest,
					"approved_digests": strings.Join(sortedUniqueStrings(approvedDigests), ","),
					"approval_ids":     strings.Join(sortedUniqueStrings(approvalIDs), ","),
				},
			})
			continue
		}

		approvalIDs := make([]string, 0, len(authorized))
		for _, pa := range authorized {
			approvalIDs = appendUnique(approvalIDs, pa.ID)
		}
		promotions = append(promotions, Promotion{
			PlanID:      pp.ID,
			ApprovalIDs: sortedUniqueStrings(approvalIDs),
			Source:      pp.source.canonical(),
			Target:      pp.target.canonical(),
			TargetTag:   pp.targetTag,
			Digest:      pp.digest,
			SourceRef:   pp.sourceRef,
			TargetRef:   pp.targetRef,
		})
	}

	// --- All-or-nothing result --------------------------------------------
	diags = sortDiagnostics(diags)
	if len(diags) > 0 {
		// Rejection: no deliverable rows may be reported.
		return &Report{Accepted: false, Promotions: nil, Diagnostics: diags}, nil
	}

	sortPromotions(promotions)
	if promotions == nil {
		promotions = []Promotion{}
	}
	return &Report{Accepted: true, Promotions: promotions, Diagnostics: []Diagnostic{}}, nil
}

// approvalSignature gives a stable content signature for duplicate approval
// ID detection. IDs are the caller's identity for a row; two rows sharing an
// ID but differing in any binding field are inconsistent.
func approvalSignature(a Approval) string {
	tags := append([]string(nil), a.TargetTags...)
	sort.Strings(tags)
	return strings.Join([]string{
		a.SourceRepo,
		a.TargetRepo,
		a.Digest,
		strings.Join(tags, ","),
	}, "\x00")
}

// sortPromotions orders deliverables by the full normalized binding tuple and
// then the plan ID, so output is independent of input row order.
func sortPromotions(ps []Promotion) {
	sort.SliceStable(ps, func(i, j int) bool {
		a, b := ps[i], ps[j]
		for _, cmp := range []func() int{
			func() int { return strings.Compare(a.Target, b.Target) },
			func() int { return strings.Compare(a.TargetTag, b.TargetTag) },
			func() int { return strings.Compare(a.Source, b.Source) },
			func() int { return strings.Compare(a.Digest, b.Digest) },
			func() int { return strings.Compare(a.PlanID, b.PlanID) },
		} {
			if c := cmp(); c != 0 {
				return c < 0
			}
		}
		return false
	})
}
