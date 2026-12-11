package parser

const (
	MAX_RUNLIST_SIZE         = 1000000
	MAX_DECOMPRESSED_FILE    = 1000000
	MAX_IDX_SIZE             = 1000000
	MAX_MFT_ENTRY_SIZE       = 32 * 1024
	MAX_USN_RECORD_SCAN_SIZE = 1024
	MAX_ATTR_NAME_LENGTH     = 1024
	MAX_FILENAME_LENGTH      = 32 * 1024

	// USN_RECORD_V2: a 60-byte header followed by the name, padded
	// to 8 bytes. The longest V2 record (a 255-character name) is
	// 576 bytes; MAX_USN_RECORD_LENGTH is a tolerant upper bound.
	USN_RECORD_V2_NAME_OFFSET = 60
	USN_RECORD_V2_MIN_LENGTH  = 64
	MAX_USN_RECORD_LENGTH     = 1024

	ATTR_TYPE_DATA                 = 128
	ATTR_TYPE_ATTRIBUTE_LIST       = 32
	ATTR_TYPE_STANDARD_INFORMATION = 16
	ATTR_TYPE_FILE_NAME            = 48
	ATTR_TYPE_INDEX_ROOT           = 144
	ATTR_TYPE_INDEX_ALLOCATION     = 160

	// Defensive upper/lower bounds used while walking on-disk
	// structures. They only trigger on malformed records and never on
	// valid filesystems.

	// An attribute record always carries at least its 16 byte header.
	minAttributeHeaderSize = 16

	// A single 32 KiB MFT entry can not legitimately hold this many
	// attributes; reaching it means a corrupt record is looping.
	maxAttributesPerEntry = 4096

	// A 32 KiB entry can not legitimately hold this many attribute
	// list members.
	maxAttributeListEntries = 65536

	// Number of $INDEX_ALLOCATION pages we will decode from one
	// attribute. Each page is 4 KiB and a corrupt size field must not
	// turn a listing into an unbounded scan.
	maxIndexPages = 100000

	// A runlist lives inside a single attribute (at most
	// MAX_RUNLIST_SIZE bytes, each run needs at least 2 bytes) so this
	// is a generous upper bound on the number of runs.
	maxRunlistEntries = MAX_RUNLIST_SIZE / 2
)
