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
	"strings"

	"github.com/google/go-containerregistry/pkg/name"
)

// identity is a normalized repository identity as produced by the name API.
//
// The registry component keeps the casing that name normalized (it applies
// the built-in docker.io -> index.docker.io rewrite but does not lowercase
// DNS authorities). Repository paths are already restricted to lowercase
// characters by name's strict grammar. Two identities compare equal only
// when their canonical spellings compare equal; host case differences are
// therefore not silently merged unless an explicit, validated Alias rule
// attributes them.
type identity struct {
	registry string // name-normalized registry authority, e.g. "example.invalid:5000"
	repo     string // RepositoryStr(), e.g. "team/viewer"
}

// canonical returns the normalized "registry/repository" spelling used for
// matching and for the stable report output.
func (i identity) canonical() string {
	return i.registry + "/" + i.repo
}

// boundaryKey folds the DNS host case (registry authorities are
// case-insensitive) while leaving the namespace path untouched. It is used
// only to validate that an alias never crosses a host or namespace boundary
// and to index declared alias equivalences.
func (i identity) boundaryKey() string {
	return strings.ToLower(i.registry) + "/" + i.repo
}

// identityFromRepository converts a parsed name.Repository into an identity.
func identityFromRepository(r name.Repository) identity {
	return identity{registry: r.RegistryStr(), repo: r.RepositoryStr()}
}

// parseRepository strictly normalizes a bare repository string with the name
// API. Strict validation requires an explicit registry authority and the full
// repository path (no implicit Docker Hub "library" namespace).
func parseRepository(s string) (identity, error) {
	r, err := name.NewRepository(s, name.StrictValidation)
	if err != nil {
		return identity{}, err
	}
	return identityFromRepository(r), nil
}

// validTag reports whether tag satisfies name's strict tag grammar. It routes
// the candidate through the real name parser instead of duplicating the
// grammar.
func validTag(tag string) bool {
	_, err := name.NewTag("audit.invalid/repository/probe:"+tag, name.StrictValidation)
	return err == nil
}

// Alias declares that the repository spelling Alias denotes the same
// repository identity as Canonical. Both strings are parsed with the same
// strict name rules as approval and plan repositories.
type Alias struct {
	// Alias is the declared alias repository spelling.
	Alias string `json:"alias"`
	// Canonical is the repository identity the alias is attributed to.
	Canonical string `json:"canonical"`
}

// Config configures the local audit check. The zero value is a configuration
// with no aliases.
type Config struct {
	// Aliases is the explicit list of repository alias equivalences.
	Aliases []Alias `json:"aliases,omitempty"`
}

// aliasTable resolves repository identities through the declared aliases.
// It is built and validated by buildAliasTable.
type aliasTable struct {
	// byBoundary maps a case-folded host + exact namespace boundary key to the
	// configured canonical identity.
	byBoundary map[string]identity
}

func newAliasTable() *aliasTable {
	return &aliasTable{byBoundary: make(map[string]identity)}
}

// resolve maps id to its configured canonical identity when an alias covers
// it, and returns id unchanged otherwise.
func (t *aliasTable) resolve(id identity) identity {
	if t == nil {
		return id
	}
	if canonical, ok := t.byBoundary[id.boundaryKey()]; ok {
		return canonical
	}
	return id
}

// ValidateConfig checks that the alias configuration is self-consistent:
// every alias and canonical must parse under the strict name rules, every
// alias must stay within the same host (DNS case-folded) and namespace path,
// and one identity must not be declared with competing canonical spellings.
// It returns a *ConfigError describing all problems found, or nil.
func ValidateConfig(cfg Config) error {
	_, diags := buildAliasTable(cfg.Aliases)
	if len(diags) == 0 {
		return nil
	}
	return &ConfigError{Diagnostics: sortDiagnostics(diags)}
}

// buildAliasTable parses and validates every alias rule. It returns the table
// (possibly partial) and all configuration diagnostics. A non-empty diagnostic
// slice means Verify must fail before inspecting any batch row.
func buildAliasTable(rules []Alias) (*aliasTable, []Diagnostic) {
	table := newAliasTable()
	var diags []Diagnostic

	for idx, rule := range rules {
		label := fmt.Sprintf("alias[%d]", idx)
		if rule.Alias == "" {
			diags = append(diags, Diagnostic{
				Code:    CodeConfigInvalid,
				Message: fmt.Sprintf("%s has an empty alias repository", label),
			})
			continue
		}
		if rule.Canonical == "" {
			diags = append(diags, Diagnostic{
				Code:    CodeConfigInvalid,
				Message: fmt.Sprintf("%s (%q) has an empty canonical repository", label, rule.Alias),
			})
			continue
		}

		aliasID, errAlias := parseRepository(rule.Alias)
		canonicalID, errCanonical := parseRepository(rule.Canonical)
		if errAlias != nil {
			diags = append(diags, Diagnostic{
				Code:    CodeConfigInvalid,
				Message: fmt.Sprintf("%s alias %q is not a valid strictly-qualified repository reference: %v", label, rule.Alias, errAlias),
				Details: map[string]string{
					"alias":     rule.Alias,
					"canonical": rule.Canonical,
				},
			})
			continue
		}
		if errCanonical != nil {
			diags = append(diags, Diagnostic{
				Code:    CodeConfigInvalid,
				Message: fmt.Sprintf("%s canonical %q is not a valid strictly-qualified repository reference: %v", label, rule.Canonical, errCanonical),
				Details: map[string]string{
					"alias":     rule.Alias,
					"canonical": rule.Canonical,
				},
			})
			continue
		}

		// The security boundary: an alias may only attribute two spellings of
		// the same repository identity. Different hosts or namespace paths are
		// never bridged, even if the tag text happens to be identical.
		if aliasID.boundaryKey() != canonicalID.boundaryKey() {
			diags = append(diags, Diagnostic{
				Code: CodeConfigInvalid,
				Message: fmt.Sprintf("repository alias %q -> %q crosses a host or namespace boundary (%s vs %s); aliases may only declare the same repository identity and must not broaden authorization",
					rule.Alias, rule.Canonical, aliasID.canonical(), canonicalID.canonical()),
				Details: map[string]string{
					"alias":              rule.Alias,
					"canonical":          rule.Canonical,
					"alias_identity":     aliasID.canonical(),
					"canonical_identity": canonicalID.canonical(),
				},
			})
			continue
		}

		key := aliasID.boundaryKey()
		if existing, ok := table.byBoundary[key]; ok && existing.canonical() != canonicalID.canonical() {
			diags = append(diags, Diagnostic{
				Code: CodeConfigInvalid,
				Message: fmt.Sprintf("alias configuration is inconsistent: identity %q is declared with competing canonical spellings %q and %q",
					key, existing.canonical(), canonicalID.canonical()),
				Details: map[string]string{
					"identity":           key,
					"existing_canonical": existing.canonical(),
					"new_canonical":      canonicalID.canonical(),
					"alias":              rule.Alias,
					"canonical":          rule.Canonical,
				},
			})
			continue
		}
		table.byBoundary[key] = canonicalID
	}

	return table, diags
}
