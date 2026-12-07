package jet

import (
	"fmt"
	"path/filepath"
	"sort"
)

// This file implements the parsing-time half of the WithStrictBlockCalls()
// option. It validates block declarations and the declaration chains produced
// by extends/import/local overrides. The runtime half lives in eval.go.

// blockSignature is a positional view of a block declaration's parameters.
type blockSignature struct {
	names     []string
	defaults  []bool
	aliasFrom []int
}

func signatureOf(params *BlockParameterList) blockSignature {
	if params == nil {
		return blockSignature{}
	}
	sig := blockSignature{
		names:     make([]string, len(params.List)),
		defaults:  make([]bool, len(params.List)),
		aliasFrom: make([]int, len(params.List)),
	}
	for i, p := range params.List {
		sig.names[i] = p.Identifier
		sig.defaults[i] = p.Expression != nil
		sig.aliasFrom[i] = -1
	}
	return sig
}

func (sig blockSignature) required(i int) bool {
	return !sig.defaults[i]
}

func blockLocation(block *BlockNode) string {
	return fmt.Sprintf("%s:%d", filepath.ToSlash(block.TemplatePath), block.signatureLine())
}

func blockSignatureError(block *BlockNode, format string, args ...interface{}) error {
	return fmt.Errorf("block %q (%s): %s", block.Name, blockLocation(block), fmt.Sprintf(format, args...))
}

// validateBlockDeclaration rejects duplicate parameter names in a single block
// declaration (strict mode only).
func validateBlockDeclaration(block *BlockNode) error {
	if block.Parameters == nil {
		return nil
	}
	seen := make(map[string]bool, len(block.Parameters.List))
	for i := range block.Parameters.List {
		p := &block.Parameters.List[i]
		if p.Identifier == "" {
			continue
		}
		if seen[p.Identifier] {
			return blockSignatureError(block, "duplicate parameter name %q in declaration", p.Identifier)
		}
		seen[p.Identifier] = true
	}
	return nil
}

// validateBlockChains checks every effective declaration chain. Chains follow
// the same order as template merging: extended template first, then imports,
// then local declarations. Every override must keep the previous declaration's
// parameter names and order, may turn required parameters optional and change
// default expressions, and may only append new parameters that have defaults.
func validateBlockChains(chains map[string][]*BlockNode) error {
	names := make([]string, 0, len(chains))
	for name := range chains {
		names = append(names, name)
	}
	sort.Strings(names)
	for _, name := range names {
		chain := chains[name]
		if len(chain) < 2 {
			continue
		}
		if err := validateBlockChain(name, chain); err != nil {
			return err
		}
	}
	return nil
}

func validateBlockChain(name string, chain []*BlockNode) error {
	base := chain[0]
	if err := validateBlockDeclaration(base); err != nil {
		return err
	}
	sig := signatureOf(base.Parameters)

	for i := 1; i < len(chain); i++ {
		block := chain[i]
		if err := validateBlockDeclaration(block); err != nil {
			return err
		}
		next := signatureOf(block.Parameters)

		// Existing parameters must keep name and order, and may not be turned
		// from optional into required.
		for j := 0; j < len(sig.names); j++ {
			if j >= len(next.names) {
				return blockSignatureError(block,
					"parameter %q (position %d) of the previous declaration in %s is missing",
					sig.names[j], j+1, blockLocation(chain[i-1]))
			}
			if next.names[j] != sig.names[j] {
				return blockSignatureError(block,
					"parameter at position %d must stay %q as declared in %s, but is %q",
					j+1, sig.names[j], blockLocation(chain[i-1]), next.names[j])
			}
			if next.required(j) && !sig.required(j) {
				return blockSignatureError(block,
					"optional parameter %q (position %d, declared in %s) must not become required",
					sig.names[j], j+1, blockLocation(chain[i-1]))
			}
		}

		// New parameters may only be appended and must have a default value.
		for j := len(sig.names); j < len(next.names); j++ {
			if next.required(j) {
				return blockSignatureError(block,
					"new parameter %q (position %d) must provide a default value",
					next.names[j], j+1)
			}
		}

		sig = next
	}
	return nil
}
