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

// Package tests contains the offline image-audit verification cases: normal
// multi-image approvals, strict case/policy differences, declared repository
// alias attribution, and multi-row conflicts. Every case drives the real
// pkg/name parsing path through pkg/audit; no registry or network is used.
package tests

import (
	"errors"
	"strings"
	"testing"

	"github.com/google/go-containerregistry/pkg/audit"
)

// Fixed, syntactically valid sha256 digests built from repeated bytes so the
// fixtures are readable and stable.
func digestFor(b byte) string {
	return "sha256:" + strings.Repeat(string(b), 64)
}

const (
	digestA = "sha256:" + "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
	digestB = "sha256:" + "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
	digestC = "sha256:" + "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc"
	digestD = "sha256:" + "dddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddd"
)

// Canonical repository identities used across the fixtures. All hosts use the
// reserved .invalid TLD so tests can never contact a real registry.
const (
	srcA = "src-a.example.invalid/team/viewer"
	dstA = "dst-a.example.invalid/team/viewer"
	srcB = "src-b.example.invalid/team/worker"
	dstB = "dst-b.example.invalid/team/worker"
	srcC = "src-c.example.invalid/team/cache"
	dstC = "dst-c.example.invalid/team/cache"
)

func diagnosticCodes(ds []audit.Diagnostic) []string {
	out := make([]string, 0, len(ds))
	for _, d := range ds {
		out = append(out, d.Code)
	}
	return out
}

func hasDiagnosticCode(ds []audit.Diagnostic, code string) bool {
	return findDiagnostic(ds, code) != nil
}

func findDiagnostic(ds []audit.Diagnostic, code string) *audit.Diagnostic {
	for i := range ds {
		if ds[i].Code == code {
			return &ds[i]
		}
	}
	return nil
}

// verifyOK runs Verify and fails the test if configuration validation or the
// call itself errors.
func verifyOK(t *testing.T, cfg audit.Config, approvals []audit.Approval, plans []audit.Plan) *audit.Report {
	t.Helper()
	rep, err := audit.Verify(cfg, approvals, plans)
	if err != nil {
		t.Fatalf("audit.Verify returned unexpected error: %v", err)
	}
	if rep == nil {
		t.Fatal("audit.Verify returned a nil report")
	}
	return rep
}

// verifyConfigError runs Verify and asserts the alias configuration is
// rejected with a *audit.ConfigError carrying diagnostics.
func verifyConfigError(t *testing.T, cfg audit.Config) *audit.ConfigError {
	t.Helper()
	rep, err := audit.Verify(cfg, nil, nil)
	if err == nil {
		t.Fatalf("expected ConfigError for %+v, got accepted report %+v", cfg, rep)
	}
	if rep != nil {
		t.Fatalf("config failure must return a nil report, got %+v", rep)
	}
	var ce *audit.ConfigError
	if !errors.As(err, &ce) {
		t.Fatalf("expected *audit.ConfigError, got %T: %v", err, err)
	}
	if len(ce.Diagnostics) == 0 {
		t.Fatal("ConfigError must carry diagnostics")
	}
	return ce
}

// assertRejectedNoDeliverables enforces the all-or-nothing guarantee: a
// rejected batch reports diagnostics and zero deliverable promotions.
func assertRejectedNoDeliverables(t *testing.T, rep *audit.Report) {
	t.Helper()
	if rep == nil {
		t.Fatal("expected a report, got nil")
	}
	if rep.Accepted {
		t.Fatalf("batch was expected to be rejected but report is accepted: %+v", rep.Promotions)
	}
	if len(rep.Promotions) != 0 {
		t.Fatalf("rejected batch leaked %d deliverable(s): %+v", len(rep.Promotions), rep.Promotions)
	}
	if len(rep.Diagnostics) == 0 {
		t.Fatal("rejected report must contain diagnostics")
	}
	if err := rep.Err(); err == nil {
		t.Fatal("Report.Err must be non-nil for a rejected report")
	}
}

func promotionByPlanID(t *testing.T, rep *audit.Report, planID string) audit.Promotion {
	t.Helper()
	for _, p := range rep.Promotions {
		if p.PlanID == planID {
			return p
		}
	}
	t.Fatalf("promotion for plan %q not found in %+v", planID, rep.Promotions)
	return audit.Promotion{}
}

// multiImageBatch returns the shuffled normal multi-image fixture used by the
// happy-path and ordering tests. The slices are deliberately out of canonical
// order to prove output ordering is independent of input order.
func multiImageBatch() (audit.Config, []audit.Approval, []audit.Plan) {
	cfg := audit.Config{}
	approvals := []audit.Approval{
		{
			ID:         "APR-B",
			SourceRepo: srcB,
			TargetRepo: dstB,
			Digest:     digestB,
			TargetTags: []string{"v2"},
		},
		{
			ID:         "APR-A",
			SourceRepo: srcA,
			TargetRepo: dstA,
			Digest:     digestA,
			TargetTags: []string{"v1", "stable"},
		},
		{
			ID:         "APR-C",
			SourceRepo: srcC,
			TargetRepo: dstC,
			Digest:     digestC,
			TargetTags: []string{"latest", "v3"},
		},
	}
	plans := []audit.Plan{
		{
			ID:        "PLAN-B1",
			SourceRef: srcB + ":v2",
			TargetRef: dstB + ":v2",
			Digest:    digestB,
		},
		{
			// Source carries the same digest inline; the tag "stable" is an
			// approved attribution tag but the binding is repo+digest.
			ID:        "PLAN-A2",
			SourceRef: srcA + "@" + digestA,
			TargetRef: dstA + ":stable",
			Digest:    digestA,
		},
		{
			ID:        "PLAN-A1",
			SourceRef: srcA + ":v1",
			TargetRef: dstA + ":v1",
			Digest:    digestA,
		},
		{
			ID:        "PLAN-C1",
			SourceRef: srcC + ":latest",
			TargetRef: dstC + ":latest",
			Digest:    digestC,
		},
		{
			ID:        "PLAN-C2",
			SourceRef: srcC + "@" + digestC,
			TargetRef: dstC + ":v3",
			Digest:    digestC,
		},
	}
	return cfg, approvals, plans
}
