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
	"reflect"
	"testing"

	"github.com/google/go-containerregistry/pkg/audit"
)

// TestNormalMultiImageApprovals checks the happy path for a batch with several
// images and several tags per approval: every plan binds to the right approval
// by source/target repository identity + inline digest, the original IDs are
// preserved, and the deliverables come out in a stable canonical order with
// normalized identities. The input slices are intentionally shuffled.
func TestNormalMultiImageApprovals(t *testing.T) {
	cfg, approvals, plans := multiImageBatch()
	rep := verifyOK(t, cfg, approvals, plans)

	if !rep.Accepted {
		t.Fatalf("expected all multi-image plans to verify, got diagnostics:\n%v", rep.Err())
	}
	if len(rep.Diagnostics) != 0 {
		t.Fatalf("accepted report should have no diagnostics, got %+v", rep.Diagnostics)
	}
	if len(rep.Promotions) != len(plans) {
		t.Fatalf("want %d promotions, got %d", len(plans), len(rep.Promotions))
	}

	// Canonical sort order is (target identity, target tag, source identity,
	// digest, plan id). With the fixture above this is the deterministic
	// sequence below, independent of the shuffled input order.
	wantOrder := []string{"PLAN-A2", "PLAN-A1", "PLAN-B1", "PLAN-C1", "PLAN-C2"}
	gotOrder := make([]string, 0, len(rep.Promotions))
	for _, p := range rep.Promotions {
		gotOrder = append(gotOrder, p.PlanID)
	}
	if !reflect.DeepEqual(gotOrder, wantOrder) {
		t.Fatalf("promotion order = %v, want stable order %v", gotOrder, wantOrder)
	}

	cases := map[string]struct {
		approvalID string
		source     string
		target     string
		tag        string
		digest     string
		sourceRef  string
		targetRef  string
	}{
		"PLAN-A1": {
			approvalID: "APR-A", source: srcA, target: dstA, tag: "v1", digest: digestA,
			sourceRef: srcA + ":v1", targetRef: dstA + ":v1",
		},
		"PLAN-A2": {
			approvalID: "APR-A", source: srcA, target: dstA, tag: "stable", digest: digestA,
			sourceRef: srcA + "@" + digestA, targetRef: dstA + ":stable",
		},
		"PLAN-B1": {
			approvalID: "APR-B", source: srcB, target: dstB, tag: "v2", digest: digestB,
			sourceRef: srcB + ":v2", targetRef: dstB + ":v2",
		},
		"PLAN-C1": {
			approvalID: "APR-C", source: srcC, target: dstC, tag: "latest", digest: digestC,
			sourceRef: srcC + ":latest", targetRef: dstC + ":latest",
		},
		"PLAN-C2": {
			approvalID: "APR-C", source: srcC, target: dstC, tag: "v3", digest: digestC,
			sourceRef: srcC + "@" + digestC, targetRef: dstC + ":v3",
		},
	}

	for planID, want := range cases {
		t.Run(planID, func(t *testing.T) {
			p := promotionByPlanID(t, rep, planID)
			if !reflect.DeepEqual(p.ApprovalIDs, []string{want.approvalID}) {
				t.Errorf("ApprovalIDs = %v, want [%s] (original approval id preserved)", p.ApprovalIDs, want.approvalID)
			}
			if p.Source != want.source {
				t.Errorf("Source = %q, want normalized %q", p.Source, want.source)
			}
			if p.Target != want.target {
				t.Errorf("Target = %q, want normalized %q", p.Target, want.target)
			}
			if p.TargetTag != want.tag {
				t.Errorf("TargetTag = %q, want %q", p.TargetTag, want.tag)
			}
			if p.Digest != want.digest {
				t.Errorf("Digest = %q, want %q", p.Digest, want.digest)
			}
			if p.SourceRef != want.sourceRef {
				t.Errorf("SourceRef = %q, want normalized name %q", p.SourceRef, want.sourceRef)
			}
			if p.TargetRef != want.targetRef {
				t.Errorf("TargetRef = %q, want normalized name %q", p.TargetRef, want.targetRef)
			}
		})
	}
}

// TestStableOutputOrderAcrossInputOrder runs the same batch with reversed plan
// and approval order and requires byte-identical ordered deliverable identity
// sequences.
func TestStableOutputOrderAcrossInputOrder(t *testing.T) {
	cfg, approvals, plans := multiImageBatch()

	first := verifyOK(t, cfg, approvals, plans)

	reversedApprovals := append([]audit.Approval(nil), approvals...)
	reversedPlans := append([]audit.Plan(nil), plans...)
	for i, j := 0, len(reversedApprovals)-1; i < j; i, j = i+1, j-1 {
		reversedApprovals[i], reversedApprovals[j] = reversedApprovals[j], reversedApprovals[i]
	}
	for i, j := 0, len(reversedPlans)-1; i < j; i, j = i+1, j-1 {
		reversedPlans[i], reversedPlans[j] = reversedPlans[j], reversedPlans[i]
	}
	second := verifyOK(t, cfg, reversedApprovals, reversedPlans)

	orderOf := func(rep *audit.Report) []string {
		out := make([]string, 0, len(rep.Promotions))
		for _, p := range rep.Promotions {
			out = append(out, p.PlanID+"|"+p.Target+"|"+p.TargetTag+"|"+p.Digest)
		}
		return out
	}
	if !reflect.DeepEqual(orderOf(first), orderOf(second)) {
		t.Fatalf("output order changed with input order:\nfirst=%v\nsecond=%v", orderOf(first), orderOf(second))
	}
}

// TestEmptyBatchIsAccepted documents the vacuous case: no rows means no
// diagnostics and an empty (non-nil) deliverable list.
func TestEmptyBatchIsAccepted(t *testing.T) {
	rep := verifyOK(t, audit.Config{}, nil, nil)
	if !rep.Accepted {
		t.Fatalf("empty batch should be accepted: %v", rep.Err())
	}
	if len(rep.Promotions) != 0 || rep.Promotions == nil {
		t.Fatalf("empty batch Promotions = %#v, want non-nil empty slice", rep.Promotions)
	}
	if len(rep.Diagnostics) != 0 {
		t.Fatalf("empty batch should have no diagnostics: %+v", rep.Diagnostics)
	}
}
