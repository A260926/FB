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

package tests

import (
	"strings"
	"testing"

	"github.com/google/go-containerregistry/pkg/audit"
)

// TestConflictingApprovalsWholeBatchRejected covers the central batch
// semantics: two approvals bind the same target repository + tag to different
// digests, and each plan would individually match one approval. The checker
// must return diagnostics for the whole batch and no deliverable rows.
func TestConflictingApprovalsWholeBatchRejected(t *testing.T) {
	approvals := []audit.Approval{
		{
			ID:         "APR-1",
			SourceRepo: srcA,
			TargetRepo: dstA,
			Digest:     digestA,
			TargetTags: []string{"v1", "stable"},
		},
		{
			ID:         "APR-2",
			SourceRepo: srcA,
			TargetRepo: dstA,
			Digest:     digestB,
			TargetTags: []string{"v1"},
		},
	}
	plans := []audit.Plan{
		{
			// Matches APR-1 exactly (digest A, tag v1) if conflicts are ignored.
			ID:        "PLAN-1",
			SourceRef: srcA + ":v1",
			TargetRef: dstA + ":v1",
			Digest:    digestA,
		},
		{
			// Matches APR-2 exactly (digest B, tag v1).
			ID:        "PLAN-2",
			SourceRef: srcA + ":v1",
			TargetRef: dstA + ":v1",
			Digest:    digestB,
		},
	}

	rep, err := audit.Verify(audit.Config{}, approvals, plans)
	if err != nil {
		t.Fatalf("Verify error: %v", err)
	}
	assertRejectedNoDeliverables(t, rep)

	d := findDiagnostic(rep.Diagnostics, audit.CodeConflictingApprovals)
	if d == nil {
		t.Fatalf("want %s diagnostic, got codes %v", audit.CodeConflictingApprovals, diagnosticCodes(rep.Diagnostics))
	}
	if !strings.Contains(d.Message, "APR-1") || !strings.Contains(d.Message, "APR-2") {
		t.Errorf("conflict message must name both approval ids, got: %s", d.Message)
	}
	if d.Details["digests"] != digestA+","+digestB {
		t.Errorf("conflict digests detail = %q, want %q,%q", d.Details["digests"], digestA, digestB)
	}
	if d.Details["approval_ids"] != "APR-1,APR-2" {
		t.Errorf("conflict approval_ids detail = %q, want APR-1,APR-2", d.Details["approval_ids"])
	}
	if d.Details["target"] != dstA || d.Details["tag"] != "v1" {
		t.Errorf("conflict cell details = target=%q tag=%q", d.Details["target"], d.Details["tag"])
	}
}

// TestSameTargetTagDifferentSourcesConflict verifies the literal rule that the
// same target tag associated with different approved digests is a conflict
// even when the approvals name different source repositories.
func TestSameTargetTagDifferentSourcesConflict(t *testing.T) {
	const dstShared = "dst-shared.example.invalid/team/app"
	approvals := []audit.Approval{
		{
			ID:         "APR-SRC-X",
			SourceRepo: "src-x.example.invalid/ns/app",
			TargetRepo: dstShared,
			Digest:     digestA,
			TargetTags: []string{"stable"},
		},
		{
			ID:         "APR-SRC-Y",
			SourceRepo: "src-y.example.invalid/ns/app",
			TargetRepo: dstShared,
			Digest:     digestC,
			TargetTags: []string{"stable"},
		},
	}
	plans := []audit.Plan{
		{
			ID:        "PLAN-X",
			SourceRef: "src-x.example.invalid/ns/app:stable",
			TargetRef: dstShared + ":stable",
			Digest:    digestA,
		},
		{
			ID:        "PLAN-Y",
			SourceRef: "src-y.example.invalid/ns/app:stable",
			TargetRef: dstShared + ":stable",
			Digest:    digestC,
		},
	}

	rep, err := audit.Verify(audit.Config{}, approvals, plans)
	if err != nil {
		t.Fatalf("Verify error: %v", err)
	}
	assertRejectedNoDeliverables(t, rep)
	d := findDiagnostic(rep.Diagnostics, audit.CodeConflictingApprovals)
	if d == nil {
		t.Fatalf("want %s, got codes %v", audit.CodeConflictingApprovals, diagnosticCodes(rep.Diagnostics))
	}
	if d.Details["tag"] != "stable" || d.Details["target"] != dstShared {
		t.Errorf("unexpected conflict cell: %+v", d.Details)
	}
	if !strings.Contains(d.Details["approval_ids"], "APR-SRC-X") ||
		!strings.Contains(d.Details["approval_ids"], "APR-SRC-Y") {
		t.Errorf("conflict must attribute both approvals: %q", d.Details["approval_ids"])
	}
}

// TestMultiRowBatchCollectsAllDiagnostics ensures a batch with several
// independent problems reports all of them in one result instead of stopping
// at the first failure or returning the rows that happened to pass.
func TestMultiRowBatchCollectsAllDiagnostics(t *testing.T) {
	approvals := []audit.Approval{
		{
			ID:         "APR-CONFLICT-1",
			SourceRepo: srcA,
			TargetRepo: dstA,
			Digest:     digestA,
			TargetTags: []string{"v1"},
		},
		{
			ID:         "APR-CONFLICT-2",
			SourceRepo: srcA,
			TargetRepo: dstA,
			Digest:     digestB,
			TargetTags: []string{"v1"},
		},
		{
			ID:         "APR-OK-B",
			SourceRepo: srcB,
			TargetRepo: dstB,
			Digest:     digestB,
			TargetTags: []string{"v2"},
		},
	}
	plans := []audit.Plan{
		{ID: "PLAN-C1", SourceRef: srcA + ":v1", TargetRef: dstA + ":v1", Digest: digestA},
		{ID: "PLAN-C2", SourceRef: srcA + ":v1", TargetRef: dstA + ":v1", Digest: digestB},
		{
			// Independent digest mismatch against APR-OK-B.
			ID:        "PLAN-BAD-DIGEST",
			SourceRef: srcB + ":v2",
			TargetRef: dstB + ":v2",
			Digest:    digestD,
		},
		{
			// Independent repository identity miss (same tag text, other repo).
			ID:        "PLAN-WRONG-REPO",
			SourceRef: srcB + ":v2",
			TargetRef: "dst-other.example.invalid/team/worker:v2",
			Digest:    digestB,
		},
	}

	rep, err := audit.Verify(audit.Config{}, approvals, plans)
	if err != nil {
		t.Fatalf("Verify error: %v", err)
	}
	assertRejectedNoDeliverables(t, rep)
	for _, code := range []string{
		audit.CodeConflictingApprovals,
		audit.CodeDigestMismatch,
		audit.CodeNoApproval,
	} {
		if !hasDiagnosticCode(rep.Diagnostics, code) {
			t.Errorf("expected batch diagnostics to include %s; got codes %v", code, diagnosticCodes(rep.Diagnostics))
		}
	}
	// Diagnostics are stable-ordered across runs.
	rep2, err := audit.Verify(audit.Config{}, approvals, plans)
	if err != nil {
		t.Fatalf("second Verify error: %v", err)
	}
	if len(rep2.Diagnostics) != len(rep.Diagnostics) {
		t.Fatalf("diagnostic count unstable: %d vs %d", len(rep.Diagnostics), len(rep2.Diagnostics))
	}
	for i := range rep.Diagnostics {
		if rep.Diagnostics[i].Code != rep2.Diagnostics[i].Code ||
			rep.Diagnostics[i].Message != rep2.Diagnostics[i].Message {
			t.Fatalf("diagnostic order/content unstable at %d:\n%+v\n%+v", i, rep.Diagnostics[i], rep2.Diagnostics[i])
		}
	}
}

// TestConsistentDuplicateApprovalsAreNotConflicts verifies that repeated
// approvals carrying the same binding and digest are consistent redundancy:
// the plan is delivered and both original approval IDs are retained.
func TestConsistentDuplicateApprovalsAreNotConflicts(t *testing.T) {
	approvals := []audit.Approval{
		{ID: "APR-DUP-1", SourceRepo: srcA, TargetRepo: dstA, Digest: digestA, TargetTags: []string{"v1"}},
		{ID: "APR-DUP-2", SourceRepo: srcA, TargetRepo: dstA, Digest: digestA, TargetTags: []string{"v1"}},
	}
	plans := []audit.Plan{{
		ID:        "PLAN-DUP",
		SourceRef: srcA + ":v1",
		TargetRef: dstA + ":v1",
		Digest:    digestA,
	}}

	rep := verifyOK(t, audit.Config{}, approvals, plans)
	if !rep.Accepted {
		t.Fatalf("consistent duplicate approvals should accept: %v", rep.Err())
	}
	p := promotionByPlanID(t, rep, "PLAN-DUP")
	if got := strings.Join(p.ApprovalIDs, ","); got != "APR-DUP-1,APR-DUP-2" {
		t.Errorf("ApprovalIDs = %v, want both consistent approval ids", p.ApprovalIDs)
	}
}

// TestDuplicateApprovalIDWithConflictingContent is a configuration/data
// consistency check: one original approval ID used for contradictory rows is
// diagnosed rather than silently attributed.
func TestDuplicateApprovalIDWithConflictingContent(t *testing.T) {
	approvals := []audit.Approval{
		{ID: "APR-SAME-ID", SourceRepo: srcA, TargetRepo: dstA, Digest: digestA, TargetTags: []string{"v1"}},
		{ID: "APR-SAME-ID", SourceRepo: srcA, TargetRepo: dstA, Digest: digestB, TargetTags: []string{"v1"}},
	}
	plans := []audit.Plan{{
		ID:        "PLAN-X",
		SourceRef: srcA + ":v1",
		TargetRef: dstA + ":v1",
		Digest:    digestA,
	}}
	rep, err := audit.Verify(audit.Config{}, approvals, plans)
	if err != nil {
		t.Fatalf("Verify error: %v", err)
	}
	assertRejectedNoDeliverables(t, rep)
	if !hasDiagnosticCode(rep.Diagnostics, audit.CodeDuplicateApprovalID) {
		t.Fatalf("want %s, got codes %v", audit.CodeDuplicateApprovalID, diagnosticCodes(rep.Diagnostics))
	}
}
