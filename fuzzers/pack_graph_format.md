# PDG1 — Pack Delta Graph description format

`PDG1` is a small, fully specified, line-oriented text format that describes a
*bounded blob/delta graph*.  The graph can be turned into a syntactically valid
Git packfile whose objects are all blobs (possibly compressed deltas of other
blobs in the same pack), so that the libgit2 indexer's delta resolution can be
exercised with mutations that keep the pack structurally meaningful.

The description is the input to the structured fuzzer in
`fuzzers/pack_graph/`.  Every legal description is *interpreted independently*
by the harness (plain `copy`/`insert` semantics in this document, see
[Delta encoding](#delta-encoding)) before any production libgit2 code runs.
Expected object ids, lengths and contents therefore never come from
`git_delta_apply` or from reading the pack back through the ODB.

## Lexical structure

* The file starts with the exact ASCII magic `PDG1` followed by a newline.
  Nothing may precede it.
* The remainder is a sequence of lines.  Each line is one directive.
* Blank lines are ignored.  A line whose first non-space character is `#` is a
  comment and ignored.
* Tokens on a line are separated by one or more ASCII spaces (`0x20`) and/or
  horizontal tabs.  No other whitespace is a separator.
* Directives and keywords are case-sensitive and upper-case.
* The file is ASCII.  Bytes outside printable ASCII (except space/tab/newline)
  make the description **syntactically invalid**.
* A trailing newline on the final line is optional.  `\r` is not accepted.

Any violation of the grammar below makes the whole description invalid.  The
tooling treats an invalid description as "ignore this input", never as a crash
(see `--replay` semantics in `fuzzers/pack_graph/replay.cc`).

## Directives

The directives may appear in any order, except that `NODE` directives are
numbered with explicit ids and need not be sorted.  All non-`COMMENT` lines
belong to exactly one of the directives below.

### `NODE` — declare one graph node

```
NODE <id> BLOB <hex>
NODE <id> DELTA REF <base-id> <op> [<op> ...]
NODE <id> DELTA OFS <base-id> <op> [<op> ...]
```

* `<id>` is a decimal integer in the range `1..32`, written without a leading
  `+` and without leading zeroes (except the literal `0`, which is never a
  valid node id).  All ids used anywhere in the file — in `NODE`, `BASE`, `REF`
  and `ORDER` — must be **distinct node identities**, i.e. every id ∈ `1..32`
  names at most one node, and no two `NODE` directives share an id.
* `BLOB` nodes have exactly one payload token: `<hex>`, a run of lowercase
  hexadecimal digits (`0-9a-f`).  Its length must be even; it is decoded to
  `len(hex)/2` raw bytes.  The empty hex run (a bare `-`, see below) means a
  zero-length blob.  Because command lines cannot represent an empty token,
  the special token `-` denotes the empty byte string wherever a hex string or
  insert byte string is expected.
* `DELTA` nodes take a delta kind (`REF` or `OFS`), exactly one base id, and
  one or more instructions.
* A `NODE` line may not appear twice for the same id.

### Instructions on a delta node

```
copy(<offset>,<length>)
insert(<hex>)
```

* `copy` copies `<length>` bytes starting at byte `<offset>` of the *plain
  content* of the named base node.  Both numbers are decimal, `0..1073741823`,
  written without `+` and without leading zeroes (the single digit `0` is
  allowed).  `offset + length` must not exceed the base's plain length.  Either
  may legally be `0`; `length == 0` contributes no bytes to the result (this is
  accepted and exercised).
* `insert` appends the decoded bytes of `<hex>` (see `-` above) literally.
  The decoded byte count must be in `0..32768`.
* Instructions are comma-free tokens; there must be no spaces *inside*
  `copy(...)`.  The separator between op tokens is one or more spaces.
  At least one instruction is required.

### `BASE` — physical order

```
BASE <id> [<id> ...]
```

Declares the node identity of each physical pack entry, in pack order, from
offset 0 (the first entry after the 12-byte pack header) upward.  Every node
declared with `NODE` must appear exactly once, and only nodes may appear.
`BASE` may be omitted when the `NODE` lines themselves are already in the
desired physical order; the tooling then uses `NODE` declaration order.  When
present, it must list exactly all declared nodes.

### `FEED` — byte supply plan

```
FEED <n> [<n> ...]
```

A non-empty list of non-negative decimal integers.  The plan describes how the
finished packfile is delivered to the indexer in a separate run: each number is
a byte count handed to `git_indexer_append` in a single call, except that the
number `0` means "pause, do not call `append` at all" (a deliberate no-op
delivery step).  The listed counts must sum to at most the pack length; any
bytes not covered by the plan ("remaining bytes") are delivered in one final
`append` drain, so a plan never needs to know the exact pack size.  A count
larger than the remaining number of bytes makes the description invalid.
A plan with a trailing shortfall is valid and exercised.

### `FAULT` — optional planned fault

```
FAULT ZERO_OPCODE <id> [ZERO_OPCODE <id> ...]
```

Zero or more entries; each names a declared delta node.  For each named node the
generated packfile keeps every node's identity, instructions, physical order and
plain contents, but the **first instruction of that delta** is encoded with the
reserved delta opcode `0x00` instead of its normal encoding.  The compressor,
the pack entry ordering, the OFS distance encodings and the outer pack checksum
are all recomputed so the only semantic change is that one opcode byte.  The
indexer must reject such a packfile (the reserved opcode is invalid), and the
harness verifies that all three delivery plans (whole, planned chunks, and
byte-by-byte) reject it, rather than only corrupting the trailing checksum.

`ZERO_OPCODE` requires the node to be a `DELTA` node.  It may appear at most
once per node.

## Limits

| limit | value |
| --- | --- |
| nodes (declared `NODE` lines) | 32 |
| depth of delta chains | 8 |
| plain size of each expanded node | 65536 bytes |
| total expanded size of all nodes | 524288 bytes |
| serialized packfile (header + entries + trailer) | 1048576 bytes |
| raw `<hex>` / inserted bytes per token | 32768 bytes |
| instructions per delta node | 256 |

Depth is the length of the longest base pointer chain ending in a `BLOB` node,
counting the delta nodes; a chain `blob -> delta` in which the blob is the base
has depth 1.  A `BLOB` node has depth 0.

## Validity rules

A description is **legal** iff all of the following hold.

1. Grammar and limits above are respected.
2. Every id referenced as a base (`REF`/`OFS` and `BASE`) names a declared
   node.
3. The graph is acyclic: following base pointers from any node terminates.
4. Every base of a delta points at a node in the same pack (all declared nodes
   are in the pack by construction).
5. An `OFS` delta's base must be *physically earlier* than the delta node in
   `BASE` order.  `REF` bases may point anywhere (earlier or later).
6. Each `copy` must lie wholly inside its base's plain content.
7. The expanded plain contents of all nodes must have pairwise **distinct Git
   object ids** (SHA-1 over `"blob <len>\0" + content`); duplicate contents or
   any OID collision makes the description illegal.
8. `FAULT` only names declared delta nodes, at most once each.

## Delta encoding

A delta node's plain content is the concatenation of its instructions in order,
where:

* `copy(offset,length)` emits `base_content[offset .. offset+length)`.
* `insert(hex)` emits the literal decoded bytes.

The packed Git delta stream for a `DELTA` node is the canonical Git binary
delta:

```
<base_plain_size varint> <result_plain_size varint>
for each injective list of instructions:
  copy: 0x80 | offset-bytes-present | length-bytes-present, then the
        little-endian offset/length bytes for the marked positions
        (a length of 0x10000 is encoded as "no length bytes")
  insert: one literal-opcode byte = byte count (1..127), followed by bytes
```

The varint for the sizes is a sequence of 7-bit little-endian groups with
continuation bit `0x80` set on all but the last byte.  Offsets are written
least-significant byte first, and a zero offset/length byte is omitted when the
value fits in a smaller form; a copy offset of 0 and length of 0x10000 therefore
encodes as a single opcode byte `0x80`.

`insert` literals are chunked into runs of at most 127 bytes, each with its own
opcode; a zero-length insert produces no opcode.  `copy(length=0)` also produces
no opcode.  A node with no emitted bytes still encodes a valid empty delta
stream (header only).

## Packfile construction

The packfile is Git pack v2:

```
"PACK"  0x00000002  <entry-count>
<entry>...
<SHA-1 of all preceding bytes>
```

Each entry is:

```
<object-header: 3-bit type, then size varint>
<zlib-deflated payload>
```

`BLOB` entry payload is the raw blob content.  `DELTA` entry payload is the
deflated Git delta stream, and the object header uses type `OFS_DELTA (6)` or
`REF_DELTA (7)`.  The delta header is followed by the base locator:

* `OFS`: zero or more big-endian-ish bytes encoding `delta_entry_offset -
  base_entry_offset` (see below); the distance is the byte distance between the
  start of the delta entry and the start of the base entry.
* `REF`: the 20 raw bytes of the base node's Git OID.

OFS distance encoding (used both to produce and to validate a pack):

```
d = distance, b[0] = d & 0x7f; while ((d >>= 7) != 0) { d -= 1; b[n++] = 0x80 | (d & 0x7f); }
bytes are written in reverse order, most significant first.
```

The reader's `get_delta_base` computes `offset = (offset + 1) << 7 | (c & 0x7f)`
for continuation bytes, therefore the encoder above is the inverse.

## Semantics

The interpretation of a legal graph is deterministic:

* a `BLOB` node's plain content is the decoded hex;
* a `DELTA` node's plain content is the concatenation of `copy`/`insert`
  results computed from its base node's already-interpreted plain content.
  Because the graph is acyclic, all nodes have a well-defined content.
* the Git object id of a node is SHA-1 over `"blob <decimal length>\0"` followed
  by the node's plain content.  All ids must be distinct.

## Rejection and mutation

The mutator in `fuzzers/pack_graph/mutator.cc` must edit an existing, legal
description; it must not rebuild a fresh random graph.  Content mutations that
would make a candidate description illegal (duplicate OID, out-of-bounds copy,
cycle, bad physical order, oversized size) are rejected and the original
description is preserved for the caller (the mutator reports failure and leaves
all resources as they were).  A mutator that produces a different but still
legal graph must keep unselected nodes' identity and instructions stable, and
must repair all downstream consequences: descendants' plain contents, the
`REF` identity bytes of `REF_DELTA` entries, the OFS distance encodings of
`OFS_DELTA` entries, and the final pack SHA-1 trailer of the whole packfile.

A zero-opcode fault is *not* repaired into some other legal graph: it is
encoded as exactly one reserved `0x00` instruction in the first position of the
named delta, with compression, entry order and outer checksum recomputed.
