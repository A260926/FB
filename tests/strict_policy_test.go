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
	"testing"

	"github.com/google/go-containerregistry/pkg/audit"
	"github.com/google/go-containerregistry/pkg/name"
)

// TestStrictCasePolicy exercises the case-sensitivity and strict-validation
// differences that the local layer must enforce on top of name's parsing.
func TestStrictCasePolicy(t *testing.T) {
	t.Run("registry host case is not merged without an alias", func(t *testing.T) {
		// name preserves the authority casing; the audit identity layer keeps
		// it too unless an explicit validated alias attributes the spellings.
		approvals := []audit.Approval{{
			ID:         "APR-CASE",
			SourceRepo: srcA,
			TargetRepo: "TARGET.Example.Invalid/team/viewer",
			Digest:     digestA,
			TargetTags: []string{"v1"},
		}}
		plans := []audit.Plan{{
			ID:        "PLAN-CASE",
			SourceRef: srcA + ":v1",
			TargetRef: "target.example.invalid/team/viewer:v1",
			Digest:    digestA,
		}}

		rep, err := audit.Verify(audit.Config{}, approvals, plans)
		if err != nil {
			t.Fatalf("Verify error: %v", err)
		}
		assertRejectedNoDeliverables(t, rep)
		d := findDiagnostic(rep.Diagnostics, audit.CodeNoApproval)
		if d == nil {
			t.Fatalf("want %s diagnostic, got codes %v", audit.CodeNoApproval, diagnosticCodes(rep.Diagnostics))
		}
		if d.Details["target"] != "target.example.invalid/team/viewer" {
			t.Errorf("normalized target detail = %q", d.Details["target"])
		}
	})

	t.Run("tags are case sensitive", func(t *testing.T) {
		cases := []struct {
			name       string
			approved   []string
			planTag    string
			wantDetail string
		}{
			{"lower approved vs upper plan", []string{"stable"}, "Stable", "stable"},
			{"upper approved vs lower plan", []string{"Stable"}, "stable", "Stable"},
		}
		for _, tc := range cases {
			t.Run(tc.name, func(t *testing.T) {
				approvals := []audit.Approval{{
					ID:         "APR-TAGCASE",
					SourceRepo: srcA,
					TargetRepo: dstA,
					Digest:     digestA,
					TargetTags: tc.approved,
				}}
				plans := []audit.Plan{{
					ID:        "PLAN-TAGCASE",
					SourceRef: srcA + ":v1",
					TargetRef: dstA + ":" + tc.planTag,
					Digest:    digestA,
				}}
				rep, err := audit.Verify(audit.Config{}, approvals, plans)
				if err != nil {
					t.Fatalf("Verify error: %v", err)
				}
				assertRejectedNoDeliverables(t, rep)
				d := findDiagnostic(rep.Diagnostics, audit.CodeTagNotApproved)
				if d == nil {
					t.Fatalf("want %s diagnostic, got codes %v", audit.CodeTagNotApproved, diagnosticCodes(rep.Diagnostics))
				}
				if d.Details["target_tag"] != tc.planTag {
					t.Errorf("target_tag detail = %q, want %q", d.Details["target_tag"], tc.planTag)
				}
				if d.Details["approved_tags"] != tc.wantDetail {
					t.Errorf("approved_tags detail = %q, want %q", d.Details["approved_tags"], tc.wantDetail)
				}
			})
		}
	})

	t.Run("uppercase repository path fails name strict grammar", func(t *testing.T) {
		approvals := []audit.Approval{{
			ID:         "APR-UPPERPATH",
			SourceRepo: "example.invalid/Team/Viewer",
			TargetRepo: dstA,
			Digest:     digestA,
			TargetTags: []string{"v1"},
		}}
		plans := []audit.Plan{{
			ID:        "PLAN-UPPERPATH",
			SourceRef: srcA + ":v1",
			TargetRef: dstA + ":v1",
			Digest:    digestA,
		}}
		rep, err := audit.Verify(audit.Config{}, approvals, plans)
		if err != nil {
			t.Fatalf("Verify error: %v", err)
		}
		assertRejectedNoDeliverables(t, rep)
		if !hasDiagnosticCode(rep.Diagnostics, audit.CodeApprovalRepoInvalid) {
			t.Fatalf("want %s, got codes %v", audit.CodeApprovalRepoInvalid, diagnosticCodes(rep.Diagnostics))
		}
	})

	t.Run("strict validation rejects defaulted shorthand references", func(t *testing.T) {
		// Anchor the policy on name's actual behavior: weak parsing defaults
		// the registry to Docker Hub; strict parsing refuses the same string.
		weak, err := name.NewTag("team/viewer:v1")
		if err != nil {
			t.Fatalf("weak NewTag should accept shorthand: %v", err)
		}
		if got := weak.Context().Name(); got != "index.docker.io/team/viewer" {
			t.Fatalf("weak normalization = %q, want index.docker.io/team/viewer", got)
		}
		if _, err := name.NewTag("team/viewer:v1", name.StrictValidation); err == nil {
			t.Fatal("strict NewTag must reject a reference without an explicit registry")
		}

		approvals := []audit.Approval{{
			ID:         "APR-SHORT",
			SourceRepo: srcA,
			TargetRepo: dstA,
			Digest:     digestA,
			TargetTags: []string{"v1"},
		}}
		plans := []audit.Plan{{
			ID:        "PLAN-SHORT-TARGET",
			SourceRef: srcA + ":v1",
			TargetRef: "team/viewer:v1", // no explicit registry: rejected by strict layer
			Digest:    digestA,
		}}
		rep, err := audit.Verify(audit.Config{}, approvals, plans)
		if err != nil {
			t.Fatalf("Verify error: %v", err)
		}
		assertRejectedNoDeliverables(t, rep)
		if !hasDiagnosticCode(rep.Diagnostics, audit.CodePlanTargetInvalid) {
			t.Fatalf("want %s, got codes %v", audit.CodePlanTargetInvalid, diagnosticCodes(rep.Diagnostics))
		}
	})

	t.Run("target must determine an explicit tag", func(t *testing.T) {
		targets := []string{
			dstA,                 // bare repository: strict tag parse fails (empty tag)
			dstA + "@" + digestA, // digest-only target carries no selectable tag
		}
		for _, target := range targets {
			t.Run(target, func(t *testing.T) {
				approvals := []audit.Approval{{
					ID:         "APR-NOTAG",
					SourceRepo: srcA,
					TargetRepo: dstA,
					Digest:     digestA,
					TargetTags: []string{"v1"},
				}}
				plans := []audit.Plan{{
					ID:        "PLAN-NOTAG",
					SourceRef: srcA + ":v1",
					TargetRef: target,
					Digest:    digestA,
				}}
				rep, err := audit.Verify(audit.Config{}, approvals, plans)
				if err != nil {
					t.Fatalf("Verify error: %v", err)
				}
				assertRejectedNoDeliverables(t, rep)
				if !hasDiagnosticCode(rep.Diagnostics, audit.CodePlanTargetInvalid) {
					t.Fatalf("target %q: want %s, got codes %v", target, audit.CodePlanTargetInvalid, diagnosticCodes(rep.Diagnostics))
				}
			})
		}
	})
}
