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
	"github.com/google/go-containerregistry/pkg/name"
)

// TestStartsFromNameParsing reproduces the small parsing example in
// task_support/baseline.sh and feeds the exact references produced by the
// real name API into the audit layer, proving normalization is grounded in
// name's actual resolution rather than reimplemented string matching.
func TestStartsFromNameParsing(t *testing.T) {
	digest := "sha256:" + strings.Repeat("2", 64)

	dref, err := name.NewDigest("example.invalid/team/viewer@"+digest, name.StrictValidation)
	if err != nil {
		t.Fatalf("name.NewDigest: %v", err)
	}
	tag, err := name.NewTag("example.invalid/team/viewer:stable", name.StrictValidation)
	if err != nil {
		t.Fatalf("name.NewTag: %v", err)
	}
	// The baseline invariant: digest and tag references share one repository
	// context and the digest identifier is preserved.
	if dref.Context().Name() != tag.Context().Name() || dref.Identifier() != digest {
		t.Fatalf("baseline name invariant broken: ctx=%q/%q id=%q want %q",
			dref.Context().Name(), tag.Context().Name(), dref.Identifier(), digest)
	}

	cfg := audit.Config{}
	approvals := []audit.Approval{{
		ID:         "APR-BASE",
		SourceRepo: dref.Context().Name(),
		TargetRepo: tag.Context().Name(),
		Digest:     digest,
		TargetTags: []string{tag.TagStr()},
	}}
	plans := []audit.Plan{{
		ID:        "PLAN-BASE",
		SourceRef: dref.Name(),
		TargetRef: tag.Name(),
		Digest:    digest,
	}}

	rep := verifyOK(t, cfg, approvals, plans)
	if !rep.Accepted {
		t.Fatalf("expected the baseline-shaped batch to be accepted: %v", rep.Err())
	}
	if len(rep.Promotions) != 1 {
		t.Fatalf("want exactly 1 promotion, got %d: %+v", len(rep.Promotions), rep.Promotions)
	}
	p := rep.Promotions[0]
	if p.PlanID != "PLAN-BASE" {
		t.Errorf("PlanID = %q, want PLAN-BASE (original plan id preserved)", p.PlanID)
	}
	if len(p.ApprovalIDs) != 1 || p.ApprovalIDs[0] != "APR-BASE" {
		t.Errorf("ApprovalIDs = %v, want [APR-BASE] (original approval id preserved)", p.ApprovalIDs)
	}
	if p.Source != dref.Context().Name() {
		t.Errorf("normalized Source = %q, want name context %q", p.Source, dref.Context().Name())
	}
	if p.Target != tag.Context().Name() {
		t.Errorf("normalized Target = %q, want name context %q", p.Target, tag.Context().Name())
	}
	if p.TargetTag != tag.TagStr() || p.TargetTag != "stable" {
		t.Errorf("TargetTag = %q, want %q", p.TargetTag, tag.TagStr())
	}
	if p.Digest != digest {
		t.Errorf("Digest = %q, want %q", p.Digest, digest)
	}
	if p.SourceRef != dref.Name() {
		t.Errorf("SourceRef = %q, want normalized name %q", p.SourceRef, dref.Name())
	}
	if p.TargetRef != tag.Name() {
		t.Errorf("TargetRef = %q, want normalized name %q", p.TargetRef, tag.Name())
	}
}
