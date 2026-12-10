package decoder

import (
	"github.com/oschwald/maxminddb-golang/v2/internal/mmdberrors"
)

// Resource limits for a single caller-requested decode operation: a
// Reader.Lookup result decode, a DecodePath lookup, one Reader.Verify data
// entry, or metadata decoding while opening a database.
//
// A file of a few hundred bytes can describe an enormous expanded structure
// through pointers that fan out to shared targets and through large declared
// container counts. Without an operation-wide bound such a decode can run
// for seconds and allocate hundreds of MiB (or more). The limits below
// follow the MaxMind-DB reader resource guidance (65,536 logical decoded
// values and a 2 MiB materialized payload allowance); real MaxMind records
// contain at most a few hundred values. Rejecting at these bounds keeps a
// hostile file's work and allocation far below the operational budget.
const (
	maxDecodedValues = 1 << 16 // 65,536 logical value occurrences
	maxPayloadBytes  = 1 << 21 // 2 MiB of materialized string/bytes/key payload
)

// errRecordTooLarge is returned when one decode operation exceeds its
// resource budget. It uses the library's existing InvalidDatabaseError type,
// so callers see the same error category as for any other corrupt database.
var errRecordTooLarge error = mmdberrors.NewInvalidDatabaseError(
	"exceeded maximum decoded record size; database is likely corrupt",
)

// withBudget returns a copy of d carrying a fresh per-operation budget. The
// receiver (in particular the Reader's shared decoder) is not modified, so
// concurrent operations keep independent counters and share only the
// immutable buffer and the concurrency safe string cache. The counters are
// inline value fields so arming a budget allocates nothing.
func (d *ReflectionDecoder) withBudget() ReflectionDecoder {
	bounded := *d
	bounded.budgetActive = true
	bounded.budgetValues = maxDecodedValues
	bounded.budgetPayload = maxPayloadBytes
	return bounded
}

// chargeValues reserves n logical value occurrences. The root value is one
// occurrence; a slice reserves one per declared element; a map reserves two
// per declared pair (its key and its value). Reservations happen before the
// destination container is allocated or traversed, so an attacker-chosen
// count can never drive a large allocation first.
func (d *ReflectionDecoder) chargeValues(n uint) error {
	if !d.budgetActive {
		return nil
	}
	if n > uint(d.budgetValues) {
		return errRecordTooLarge
	}
	d.budgetValues -= uint32(n)
	return nil
}

// chargePayload reserves n bytes of payload that the decode materializes
// (a string or byte value, or a map key). It is charged once per logical
// occurrence, so repeated pointers to one large target consume the allowance
// for every occurrence as the spec's per-occurrence accounting requires.
func (d *ReflectionDecoder) chargePayload(n uint) error {
	if !d.budgetActive {
		return nil
	}
	if n > uint(d.budgetPayload) {
		return errRecordTooLarge
	}
	d.budgetPayload -= uint32(n)
	return nil
}

// chargeContainer reserves the declared child occurrences of a map or slice.
func (d *ReflectionDecoder) chargeContainer(kind Kind, size uint) error {
	if !d.budgetActive {
		return nil
	}
	switch kind {
	case KindMap:
		// Two occurrences per pair (key and value); guard the doubling.
		if size > uint(d.budgetValues)/2 {
			return errRecordTooLarge
		}
		return d.chargeValues(size * 2)
	case KindSlice:
		return d.chargeValues(size)
	default:
		return nil
	}
}
