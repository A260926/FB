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

// TestAliasAttribution shows that explicitly declared aliases attribute
// case-variant spellings to one repository identity: the approval and plan use
// different host casing and the alias configuration bridges them, with the
// configured canonical identity reported in the output.
func TestAliasAttribution(t *testing.T) {
	cfg := audit.Config{Aliases: []audit.Alias{
		{Alias: "SRC.Example.Invalid/team/viewer", Canonical: "src.example.invalid/team/viewer"},
		{Alias: "TARGET.Example.Invalid/team/viewer", Canonical: "target.example.invalid/team/viewer"},
	}}

	// The configuration itself must validate under the same strict rules.
	if err := audit.ValidateConfig(cfg); err != nil {
		t.Fatalf("valid alias config rejected: %v", err)
	}

	approvals := []audit.Approval{{
		ID:         "APR-ALIAS",
		SourceRepo: "SRC.Example.Invalid/team/viewer",
		TargetRepo: "TARGET.Example.Invalid/team/viewer",
		Digest:     digestA,
		TargetTags: []string{"v1", "stable"},
	}}
	plans := []audit.Plan{
		{
			// The plan references use the uppercase alias spellings with tags;
			// name parses them and alias resolution canonicalizes the identity.
			ID:        "PLAN-ALIAS-V1",
			SourceRef: "SRC.Example.Invalid/team/viewer:v1",
			TargetRef: "TARGET.Example.Invalid/team/viewer:v1",
			Digest:    digestA,
		},
		{
			ID:        "PLAN-ALIAS-STABLE",
			SourceRef: "SRC.Example.Invalid/team/viewer@" + digestA,
			TargetRef: "TARGET.Example.Invalid/team/viewer:stable",
			Digest:    digestA,
		},
	}

	rep := verifyOK(t, cfg, approvals, plans)
	if !rep.Accepted {
		t.Fatalf("aliased batch should verify: %v", rep.Err())
	}
	if len(rep.Promotions) != 2 {
		t.Fatalf("want 2 promotions, got %d: %+v", len(rep.Promotions), rep.Promotions)
	}
	for _, p := range rep.Promotions {
		if p.Source != "src.example.invalid/team/viewer" {
			t.Errorf("%s: normalized Source = %q, want configured canonical", p.PlanID, p.Source)
		}
		if p.Target != "target.example.invalid/team/viewer" {
			t.Errorf("%s: normalized Target = %q, want configured canonical", p.PlanID, p.Target)
		}
		if len(p.ApprovalIDs) != 1 || p.ApprovalIDs[0] != "APR-ALIAS" {
			t.Errorf("%s: ApprovalIDs = %v, want [APR-ALIAS]", p.PlanID, p.ApprovalIDs)
		}
		if p.Digest != digestA {
			t.Errorf("%s: Digest = %q", p.PlanID, p.Digest)
		}
	}
	if got := rep.Promotions[0].PlanID; got != "PLAN-ALIAS-STABLE" {
		// stable < v1 in the canonical tag ordering.
		t.Errorf("ordered first plan = %q, want PLAN-ALIAS-STABLE", got)
	}
}

// TestAliasConfigBoundaries verifies that self-inconsistent or
// boundary-crossing alias configuration fails fast with config diagnostics and
// no report, before any batch row is considered.
func TestAliasConfigBoundaries(t *testing.T) {
	cases := []struct {
		name    string
		aliases []audit.Alias
	}{
		{
			name:    "alias crossing different hosts",
			aliases: []audit.Alias{{Alias: "a.example.invalid/ns/app", Canonical: "b.example.invalid/ns/app"}},
		},
		{
			name:    "alias crossing different namespaces",
			aliases: []audit.Alias{{Alias: "reg.example.invalid/ns1/app", Canonical: "reg.example.invalid/ns2/app"}},
		},
		{
			name: "competing canonical spellings for one identity",
			aliases: []audit.Alias{
				{Alias: "X.Example.Invalid/team/viewer", Canonical: "x.example.invalid/team/viewer"},
				{Alias: "x.example.invalid/team/viewer", Canonical: "X.EXAMPLE.INVALID/team/viewer"},
			},
		},
		{
			name:    "alias spelling violating strict repository grammar",
			aliases: []audit.Alias{{Alias: "reg.example.invalid/Team/App", Canonical: "reg.example.invalid/team/app"}},
		},
		{
			name:    "empty alias",
			aliases: []audit.Alias{{Alias: "", Canonical: "reg.example.invalid/team/app"}},
		},
		{
			name:    "empty canonical",
			aliases: []audit.Alias{{Alias: "reg.example.invalid/team/app", Canonical: ""}},
		},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			cfg := audit.Config{Aliases: tc.aliases}
			ce := verifyConfigError(t, cfg)
			if !hasDiagnosticCode(ce.Diagnostics, audit.CodeConfigInvalid) {
				t.Fatalf("want %s diagnostic, got codes %v", audit.CodeConfigInvalid, diagnosticCodes(ce.Diagnostics))
			}
			if err := audit.ValidateConfig(cfg); err == nil {
				t.Fatal("ValidateConfig should reject the same configuration")
			}
		})
	}
}

// TestAliasDoesNotWidenAuthorization is the core anti-confusion guarantee:
// even with a valid case-equivalence alias configured, a plan targeting a
// different host that happens to use the same tag text is not attributed to
// the approval.
func TestAliasDoesNotWidenAuthorization(t *testing.T) {
	cfg := audit.Config{Aliases: []audit.Alias{
		{Alias: "Dst-A.Example.Invalid/team/viewer", Canonical: dstA},
	}}
	approvals := []audit.Approval{{
		ID:         "APR-ALIAS-BOUND",
		SourceRepo: srcA,
		TargetRepo: dstA,
		Digest:     digestA,
		TargetTags: []string{"stable"},
	}}
	plans := []audit.Plan{{
		// Same tag "stable" and same namespace path, but a different host.
		ID:        "PLAN-OTHER-HOST",
		SourceRef: srcA + ":stable",
		TargetRef: "dst-other.example.invalid/team/viewer:stable",
		Digest:    digestA,
	}}

	rep, err := audit.Verify(cfg, approvals, plans)
	if err != nil {
		t.Fatalf("Verify error: %v", err)
	}
	assertRejectedNoDeliverables(t, rep)
	if !hasDiagnosticCode(rep.Diagnostics, audit.CodeNoApproval) {
		t.Fatalf("want %s, got codes %v", audit.CodeNoApproval, diagnosticCodes(rep.Diagnostics))
	}
	d := findDiagnostic(rep.Diagnostics, audit.CodeNoApproval)
	if d.Details["target"] != "dst-other.example.invalid/team/viewer" {
		t.Errorf("target detail = %q", d.Details["target"])
	}
}
