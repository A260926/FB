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
)

// rejectionCase mutates the valid base batch for one failure mode.
type rejectionCase struct {
	name      string
	mutate    func(cfg *audit.Config, approvals *[]audit.Approval, plans *[]audit.Plan)
	wantCode  string
	wantCodes []string // optional additional codes that must also be present
}

// TestRejectionCasesHaveNoDeliverables is the concentrated guarantee that every
// rejection path returns diagnostics for the whole batch and never a usable
// deliverable list.
func TestRejectionCasesHaveNoDeliverables(t *testing.T) {
	cases := []rejectionCase{
		{
			name: "inline digest differs from approved digest",
			mutate: func(_ *audit.Config, _ *[]audit.Approval, plans *[]audit.Plan) {
				(*plans)[0].Digest = digestC
			},
			wantCode: audit.CodeDigestMismatch,
		},
		{
			name: "source reference digest differs from inline digest",
			mutate: func(_ *audit.Config, _ *[]audit.Approval, plans *[]audit.Plan) {
				(*plans)[0].SourceRef = srcA + "@" + digestB
				(*plans)[0].Digest = digestA
			},
			wantCode: audit.CodeSourceDigestMismatch,
		},
		{
			name: "target tag not applicable to approval",
			mutate: func(_ *audit.Config, _ *[]audit.Approval, plans *[]audit.Plan) {
				(*plans)[0].TargetRef = dstA + ":latest"
			},
			wantCode: audit.CodeTagNotApproved,
		},
		{
			name: "same tag text in a different target repository is not the same review",
			mutate: func(_ *audit.Config, _ *[]audit.Approval, plans *[]audit.Plan) {
				(*plans)[0].TargetRef = "dst-other.example.invalid/team/viewer:v1"
			},
			wantCode: audit.CodeNoApproval,
		},
		{
			name: "same tag text in a different source repository is not the same review",
			mutate: func(_ *audit.Config, _ *[]audit.Approval, plans *[]audit.Plan) {
				(*plans)[0].SourceRef = "src-other.example.invalid/team/viewer:v1"
			},
			wantCode: audit.CodeNoApproval,
		},
		{
			name: "digest-only target cannot determine a tag",
			mutate: func(_ *audit.Config, _ *[]audit.Approval, plans *[]audit.Plan) {
				(*plans)[0].TargetRef = dstA + "@" + digestA
			},
			wantCode: audit.CodePlanTargetInvalid,
		},
		{
			name: "bare repository target has no tag",
			mutate: func(_ *audit.Config, _ *[]audit.Approval, plans *[]audit.Plan) {
				(*plans)[0].TargetRef = dstA
			},
			wantCode: audit.CodePlanTargetInvalid,
		},
		{
			name: "shorthand target fails strict validation",
			mutate: func(_ *audit.Config, _ *[]audit.Approval, plans *[]audit.Plan) {
				(*plans)[0].TargetRef = "team/viewer:v1"
			},
			wantCode: audit.CodePlanTargetInvalid,
		},
		{
			name: "URL-scheme source reference is rejected by name",
			mutate: func(_ *audit.Config, _ *[]audit.Approval, plans *[]audit.Plan) {
				(*plans)[0].SourceRef = "https://" + srcA + ":v1"
			},
			wantCode: audit.CodePlanSourceInvalid,
		},
		{
			name: "invalid inline digest",
			mutate: func(_ *audit.Config, _ *[]audit.Approval, plans *[]audit.Plan) {
				(*plans)[0].Digest = "sha256:not-hex"
			},
			wantCode: audit.CodePlanDigestInvalid,
		},
		{
			name: "invalid approved digest",
			mutate: func(_ *audit.Config, approvals *[]audit.Approval, _ *[]audit.Plan) {
				(*approvals)[0].Digest = "sha256:zzzz"
			},
			wantCode: audit.CodeApprovalDigestInvalid,
		},
		{
			name: "uppercase namespace in approval repository",
			mutate: func(_ *audit.Config, approvals *[]audit.Approval, _ *[]audit.Plan) {
				(*approvals)[0].TargetRepo = "example.invalid/Team/Viewer"
			},
			wantCode: audit.CodeApprovalRepoInvalid,
		},
		{
			name: "approval without target tags",
			mutate: func(_ *audit.Config, approvals *[]audit.Approval, _ *[]audit.Plan) {
				(*approvals)[0].TargetTags = nil
			},
			wantCode: audit.CodeApprovalNoTags,
		},
		{
			name: "missing plan id",
			mutate: func(_ *audit.Config, _ *[]audit.Approval, plans *[]audit.Plan) {
				(*plans)[0].ID = ""
			},
			wantCode: audit.CodePlanIDMissing,
		},
		{
			name: "missing approval id",
			mutate: func(_ *audit.Config, approvals *[]audit.Approval, _ *[]audit.Plan) {
				(*approvals)[0].ID = ""
			},
			wantCode: audit.CodeApprovalIDMissing,
		},
		{
			name: "duplicate caller plan ids",
			mutate: func(_ *audit.Config, _ *[]audit.Approval, plans *[]audit.Plan) {
				*plans = append(*plans, (*plans)[0])
			},
			wantCode: audit.CodeDuplicatePlanID,
		},
		{
			name: "invalid alias config is a config error not a report",
			mutate: func(cfg *audit.Config, _ *[]audit.Approval, _ *[]audit.Plan) {
				cfg.Aliases = []audit.Alias{{Alias: "a.example.invalid/x/y", Canonical: "b.example.invalid/x/y"}}
			},
			wantCode: audit.CodeConfigInvalid,
		},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			cfg := audit.Config{}
			approvals := []audit.Approval{{
				ID:         "APR-OK",
				SourceRepo: srcA,
				TargetRepo: dstA,
				Digest:     digestA,
				TargetTags: []string{"v1", "stable"},
			}}
			plans := []audit.Plan{{
				ID:        "PLAN-OK",
				SourceRef: srcA + ":v1",
				TargetRef: dstA + ":v1",
				Digest:    digestA,
			}}
			tc.mutate(&cfg, &approvals, &plans)

			// The alias-config case fails before a Report exists.
			if tc.wantCode == audit.CodeConfigInvalid {
				ce := verifyConfigError(t, cfg)
				if !hasDiagnosticCode(ce.Diagnostics, tc.wantCode) {
					t.Fatalf("want config code %s, got %v", tc.wantCode, diagnosticCodes(ce.Diagnostics))
				}
				return
			}

			rep, err := audit.Verify(cfg, approvals, plans)
			if err != nil {
				t.Fatalf("Verify returned unexpected Go error: %v", err)
			}
			assertRejectedNoDeliverables(t, rep)
			if !hasDiagnosticCode(rep.Diagnostics, tc.wantCode) {
				t.Fatalf("want diagnostic code %s, got codes %v", tc.wantCode, diagnosticCodes(rep.Diagnostics))
			}
			for _, extra := range tc.wantCodes {
				if !hasDiagnosticCode(rep.Diagnostics, extra) {
					t.Errorf("also want code %s, got codes %v", extra, diagnosticCodes(rep.Diagnostics))
				}
			}
			// The rejected plan must never appear as a deliverable under its id.
			for _, p := range rep.Promotions {
				if p.PlanID == "PLAN-OK" {
					t.Fatalf("rejected plan PLAN-OK leaked as deliverable: %+v", p)
				}
			}
		})
	}
}

// TestSourceDigestAgreementIsAccepted pins the positive counterpart of the
// source-digest mismatch rule: a source reference carrying the same digest as
// the inline artifact digest verifies.
func TestSourceDigestAgreementIsAccepted(t *testing.T) {
	cfg := audit.Config{}
	approvals := []audit.Approval{{
		ID:         "APR-SRC-DIG",
		SourceRepo: srcA,
		TargetRepo: dstA,
		Digest:     digestA,
		TargetTags: []string{"v1"},
	}}
	plans := []audit.Plan{{
		ID:        "PLAN-SRC-DIG",
		SourceRef: srcA + "@" + digestA,
		TargetRef: dstA + ":v1",
		Digest:    digestA,
	}}
	rep := verifyOK(t, cfg, approvals, plans)
	if !rep.Accepted {
		t.Fatalf("matching source digest should accept: %v", rep.Err())
	}
	p := promotionByPlanID(t, rep, "PLAN-SRC-DIG")
	if p.Digest != digestA || p.Source != srcA {
		t.Fatalf("unexpected promotion: %+v", p)
	}
}
