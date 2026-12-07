// Copyright 2026 Ulrich Kunitz. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package lzma

import "fmt"

// Resource names reported by BudgetError.
const (
	// resourceOutput identifies the cumulative decoded-output budget.
	resourceOutput = "output"
	// resourceChunks identifies the admitted-chunk budget.
	resourceChunks = "chunks"
)

// BudgetError reports that an LZMA2 chunk could not be admitted against
// the resource budget of its reader. The chunk is rejected as a whole
// before any of its compressed payload is consumed or decoded, so the
// decoded prefix produced by earlier, already admitted chunks stays
// intact.
//
// Resource is "output" when the chunk's full declared decoded length
// would exceed MaxOutputSize, and "chunks" when admitting it would
// exceed MaxChunks. If both dimensions would be exceeded, Resource is
// always "output". Limit is the configured limit of the dimension
// (never zero for the reported dimension), Used is the amount already
// reserved before the rejected chunk, and Requested is the amount this
// chunk asked for: its full declared decoded length for "output" and 1
// for "chunks".
type BudgetError struct {
	// Resource names the exhausted dimension: "output" or "chunks".
	Resource string
	// Limit is the configured limit for Resource.
	Limit uint64
	// Used is the amount reserved before the rejected chunk.
	Used uint64
	// Requested is the amount the rejected chunk declared: its full
	// decoded length for output, 1 for chunks.
	Requested uint64
}

// Error implements the error interface.
func (e *BudgetError) Error() string {
	return fmt.Sprintf("lzma: %s budget exceeded: limit %d, used %d, requested %d",
		e.Resource, e.Limit, e.Used, e.Requested)
}

// ChunkBudget is the admission ledger shared by the LZMA2 readers that
// decode one logical attachment. Container formats such as xz create a
// single ChunkBudget and bind every block and every concatenated stream
// to it, so allowances are not refreshed at block, stream or padding
// boundaries. A Reader2 created without a shared ledger owns a private
// one.
//
// The zero value is a valid ledger with both dimensions unlimited.
type ChunkBudget struct {
	// MaxOutputSize limits the cumulative decoded output. Zero means
	// the dimension is unlimited.
	MaxOutputSize uint64
	// MaxChunks limits the number of admitted non-EOS chunks. Zero
	// means the dimension is unlimited.
	MaxChunks uint64

	usedOutput uint64
	usedChunks uint64
}

// reserve admits one legal, non-EOS chunk against both dimensions. The
// full declared decoded length and one chunk slot are reserved together
// atomically: a failed reservation changes no counters. The output
// dimension is checked first, so a chunk exceeding both reports the
// output error. The caller must have validated the chunk header and the
// chunk-state transition before calling reserve and must not have
// consumed any of the chunk payload.
func (b *ChunkBudget) reserve(declared uint64) error {
	if b.MaxOutputSize != 0 {
		// usedOutput never exceeds MaxOutputSize, so the subtraction
		// cannot underflow and the comparison cannot overflow.
		if declared > b.MaxOutputSize-b.usedOutput {
			return &BudgetError{
				Resource:  resourceOutput,
				Limit:     b.MaxOutputSize,
				Used:      b.usedOutput,
				Requested: declared,
			}
		}
	}
	if b.MaxChunks != 0 {
		if b.usedChunks >= b.MaxChunks {
			return &BudgetError{
				Resource:  resourceChunks,
				Limit:     b.MaxChunks,
				Used:      b.usedChunks,
				Requested: 1,
			}
		}
	}
	b.usedOutput += declared
	b.usedChunks++
	return nil
}
