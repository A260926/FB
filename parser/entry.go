package parser

import (
	"fmt"
	"strings"
	"time"
	"unsafe"

	"github.com/Velocidex/ordereddict"
)

func (self *EntryObject) Debug() {
	fmt.Println(self.DebugString())
}

// Gets the log entry and parse the fields according to documentation
// at
// https://www.freedesktop.org/software/systemd/man/latest/systemd.journal-fields.html
func (self *EntryObject) GetParsed(ctx *JournalFile, size int64) *ordereddict.Dict {
	return self.getParsed(&journalReader{file: ctx}, size)
}

func (self *EntryObject) getParsed(ctx *journalReader, size int64) *ordereddict.Dict {
	// This contains system specified fields that can not be changed
	// by the logging client (all fields with leading _)
	system := ordereddict.NewDict().Set("Seq", self.seqnum())

	// Event specific data set by the logging client.
	event_data := ordereddict.NewDict()

	result := ordereddict.NewDict().
		Set("System", system).
		Set("EventData", event_data)

	// Add timestamps and such
	system.Set("Timestamp", time.Unix(0, self.realtime()*1000))

	ctx.forEachItemValue(self.Offset, size, func(idx int, item string) {
		// Split at the first '=' only; the value may contain more.
		separator := strings.IndexByte(item, '=')
		// Should not really happen but we capture it anyway
		if separator < 0 {
			event_data.Set(fmt.Sprintf("Item%d", idx), item)
			return
		}

		field := item[:separator]
		value := item[separator+1:]
		switch field {
		case "ERRONO", "CODE_LINE", "SYSLOG_FACILITY", "SYSLOG_PID", "TID":
			if int_val, err := ToInt64(value); err == nil {
				event_data.Set(field, int_val)
				return
			}

		case "_PID", "_PPID", "_UID", "_EUID", "_FSUID", "_EGID",
			"_GID", "_AUDIT_LOGINUID", "_AUDIT_SESSION",
			"_AUDIT_TYPE", "_AUDIT_ID", "_AUDIT_FIELD_SYSCALL",
			"_AUDIT_FIELD_EXIT", "_AUDIT_FIELD_SUID",
			"_AUDIT_FIELD_SGID":
			if int_val, err := ToInt64(value); err == nil {
				system.Set(field, int_val)
				return
			}

		case "SYSLOG_TIMESTAMP":
			if int_val, err := ToInt64(value); err == nil {
				event_data.Set(field, time.Unix(int_val, 0))
				return
			}

		case "_SOURCE_REALTIME_TIMESTAMP":
			if int_val, err := ToInt64(value); err == nil {
				system.Set(field[1:], time.Unix(0, int_val*1000))
				return
			}

		case "PRIORITY":
			if priority, err := ToInt64(value); err == nil {
				event_data.Set(field, priority)
				return
			}

		default:
		}

		if strings.HasPrefix(field, "_") {
			system.Set(field, value)
		} else {
			event_data.Set(field, value)
		}
	})

	return result
}

// Gets the raw log entry without interpreting the data.
func (self *EntryObject) GetRaw(ctx *JournalFile, size int64) *ordereddict.Dict {
	return self.getRaw(&journalReader{file: ctx}, size)
}

func (self *EntryObject) getRaw(ctx *journalReader, size int64) *ordereddict.Dict {
	result := ordereddict.NewDict().Set("Seq", self.seqnum())

	// Add timestamps and such
	result.Set("Timestamp", time.Unix(0, self.realtime()*1000))

	ctx.forEachItemValue(self.Offset, size, func(idx int, item string) {
		separator := strings.IndexByte(item, '=')
		if separator < 0 {
			result.Set(fmt.Sprintf("Item%d", idx), item)
			return
		}

		field := item[:separator]
		value := item[separator+1:]

		// An entry can have a field more than once.
		switch seen, _ := result.Get(field); values := seen.(type) {
		case string:
			result.Set(field, []string{values, value})
		case []string:
			result.Set(field, append(values, value))
		default:
			result.Set(field, value)
		}
	})

	return result
}

// dataObject describes a validated OBJECT_DATA object.
type dataObject struct {
	offset        int64
	payloadOffset int64
	payloadLen    int64
	flags         byte
}

// readDataObject reads and validates the header of the DATA object at offset.
// It never allocates: scratch must have room for a full object header.
func (self *journalReader) readDataObject(offset int64, scratch []byte) (dataObject, bool) {
	result := dataObject{offset: offset}
	file := self.file

	if offset <= 0 || offset < file.headerSize ||
		offset > file.arenaEnd()-objectHeaderSize || len(scratch) < objectHeaderSize {
		return result, false
	}

	n, _ := file.Reader.ReadAt(scratch[:objectHeaderSize], offset)
	if n < objectHeaderSize || scratch[0] != objectTypeData {
		return result, false
	}
	size := readInt64(scratch[8:])

	payloadOffsetInObject := int64(file.Profile.Off_DataObject_payload)
	if file.IsCompact {
		payloadOffsetInObject = file.Profile.Off_CompatDataObject_payload
	}

	// The size field is not trusted: a torn or corrupted object can
	// declare a size far beyond the arena. Reject it before it is used
	// to compute an allocation.
	if size < objectHeaderSize+payloadOffsetInObject ||
		size > file.arenaEnd()-offset ||
		size-objectHeaderSize-payloadOffsetInObject > maxDataSize {
		return result, false
	}

	result.payloadOffset = offset + objectHeaderSize + payloadOffsetInObject
	result.payloadLen = size - objectHeaderSize - payloadOffsetInObject
	result.flags = scratch[1]
	return result, true
}

// payload returns the (possibly decompressed) payload of a DATA object.
//
// DATA objects are shared between entries. When an object is expensive to
// decode its value is cached for the duration of the read, so a large or
// damaged object is decoded (or rejected) once instead of once per
// reference. Small plain objects are read directly, which is cheaper than
// retaining them.
func (self *journalReader) payload(data dataObject) (string, bool) {
	cacheable := data.flags&(objectCompressedXZ|objectCompressedLZ4|objectCompressedZSTD) != 0 ||
		data.payloadLen > payloadCacheThreshold
	if !cacheable {
		return self.decodePayload(data)
	}

	if entry := &self.payloadCache[self.payloadCacheHash(data.offset)]; entry.offset == data.offset {
		return entry.value, entry.ok
	}

	value, ok := self.decodePayload(data)
	// Bound the retained memory. A value too large to keep is simply
	// decoded again if the object is referenced later; a rejected object
	// is remembered with ok=false so it is not decoded again either.
	if self.payloadCacheBytes+int64(len(value)) <= maxPayloadCacheBytes {
		entry := &self.payloadCache[self.payloadCacheHash(data.offset)]
		if entry.value != "" || entry.offset != 0 {
			self.payloadCacheBytes -= int64(len(entry.value))
		}
		*entry = payloadResult{offset: data.offset, value: value, ok: ok}
		self.payloadCacheBytes += int64(len(value))
	}
	return value, ok
}

func (self *journalReader) payloadCacheHash(offset int64) uint64 {
	return (uint64(offset) / 8) % payloadCacheSlots
}

func (self *journalReader) decodePayload(data dataObject) (string, bool) {
	if data.payloadLen <= 0 || data.payloadLen > maxDataSize {
		return "", false
	}

	if data.flags&objectCompressedXZ != 0 {
		// The XZ decoder reads the block data from the file directly,
		// so a large compressed field is never copied first.
		decompressed, err := decompressXZPayload(self.file, data)
		if err != nil {
			return "", false
		}
		return bytesToString(decompressed), true
	}

	if data.flags&(objectCompressedLZ4|objectCompressedZSTD) != 0 {
		// Both formats must be handed to the decoder whole.
		compressed := self.readPayloadBytes(data)
		if compressed == nil {
			return "", false
		}
		decompressed, err := decompressPayload(self, data.flags, compressed)
		if err != nil {
			return "", false
		}
		// The decompressor's output is owned here and never reused.
		return bytesToString(decompressed), true
	}

	// Uncompressed payloads are read straight into a string sized exactly
	// for them, with no intermediate copy.
	value := make([]byte, data.payloadLen)
	n, err := self.file.Reader.ReadAt(value, data.payloadOffset)
	if err != nil && n <= 0 {
		return "", false
	}
	if n <= 0 {
		return "", false
	}
	return bytesToString(value[:n]), true
}

// readPayloadBytes reads the payload of a DATA object into the reusable
// scratch buffer. The returned slice is only valid until the next payload is
// read; it is used solely as decompressor input.
func (self *journalReader) readPayloadBytes(data dataObject) []byte {
	if int64(cap(self.payloadScratch)) < data.payloadLen {
		self.payloadScratch = make([]byte, data.payloadLen)
	}
	value := self.payloadScratch[:data.payloadLen]
	n, err := self.file.Reader.ReadAt(value, data.payloadOffset)
	if err != nil && n <= 0 {
		return nil
	}
	if n <= 0 {
		return nil
	}
	return value[:n]
}

// bytesToString converts a freshly allocated byte slice to a string without
// copying it. The caller must never modify the slice afterwards. All slices
// passed here are created per payload and are never reused.
func bytesToString(data []byte) string {
	if len(data) == 0 {
		return ""
	}
	return unsafe.String(&data[0], len(data))
}

// maxEntryItems bounds the number of item references read from a single
// entry. A corrupted entry size must not make us loop for a very long time.
const maxEntryItems = 1 << 20

// forEachItem calls the visitor with the offset of every item of the entry,
// in order. Iteration stops at the end of the entry object, not at the end of
// the file.
func (self *JournalFile) forEachItem(entryOffset, entrySize int64, visitor func(offset int64)) {
	itemSize := int64(16)
	if self.IsCompact {
		itemSize = int64(self.Profile.CompatEntryItem(self.Reader, 0).Size())
	}
	if itemSize <= 0 || entrySize <= entryFieldsSize {
		return
	}

	count := (entrySize - entryFieldsSize) / itemSize
	if count > maxEntryItems {
		count = maxEntryItems
	}

	// Item references start after the three uint64 fields of the entry.
	start := entryOffset + entryFieldsSize

	var scratch [16]byte
	for i := int64(0); i < count; i++ {
		offset := start + i*itemSize
		n, _ := self.Reader.ReadAt(scratch[:itemSize], offset)
		if n < int(itemSize) {
			return
		}
		if itemSize == 4 {
			visitor(int64(uint32(scratch[0]) | uint32(scratch[1])<<8 |
				uint32(scratch[2])<<16 | uint32(scratch[3])<<24))
		} else {
			visitor(readInt64(scratch[:8]))
		}
	}
}

// forEachItemValue calls the visitor with the field strings of the entry that
// could be read. Damaged fields are skipped without affecting the others.
// idx counts the readable fields, matching the Item<N> naming of the original
// parser.
func (self *journalReader) forEachItemValue(entryOffset, entrySize int64, visitor func(idx int, value string)) {
	var scratch [objectHeaderSize]byte
	idx := 0

	self.file.forEachItem(entryOffset, entrySize, func(offset int64) {
		data, ok := self.readDataObject(offset, scratch[:])
		if !ok {
			// A damaged field must not hide the other fields of
			// the entry, or the entries after it.
			return
		}
		value, ok := self.payload(data)
		if !ok {
			return
		}
		visitor(idx, value)
		idx++
	})
}
