This is the public interface contract for the bounded firmware analysis model.
The model excludes page tables, Smepmp, PMA and trap handlers.

State and input
- RV32 arithmetic wraps at 32 bits. x[0] must be zero initially and stays zero.
- Physical domain is [0,2^32), G=0, 16 PMP entries. addr values store only low
  30 bits; initial values outside that mask are invalid, writes are masked.
- cfg bits are L=0x80,A=0x18,X=4,W=2,R=1. Initial cfg bits 0x60, or W=1,R=0,
  are invalid. mstatus only stores MPRV bit17 and MPP bits12:11; initial other
  bits or MPP=2 are invalid. mstatus writes retain only these fields and MPP=2
  is a reserved diagnostic. PMP CSR IDs are 0x3a0..0x3a3 and 0x3b0..0x3bf;
  mstatus is 0x300. Initial states can include locked entries.
- Invalid initial State, protection ranges or Query throw std::invalid_argument.
  Ranges must have 0<=lo<hi<=2^32 and be pairwise disjoint; input order arbitrary.
  Empty ranges are accepted as an empty list. Queries have size>0 with no wrap
  and address+size<=2^32, and exactly one valid access bit/privilege.

Model
- OFF matches nothing. TOR is [prev.addr*4,addr*4), with zero lower bound for
  entry0; lower>=upper means empty. NA4 has size4. NAPOT uses the low contiguous
  ones to encode its naturally aligned range; clip its end to physical domain.
  All interval arithmetic uses uint64_t and large areas remain sparse.
- The lowest-index entry intersecting any byte wins, even if its permissions
  deny. Partial coverage denies the whole access for every privilege, including
  unlocked M. Full unlocked M matches bypass R/W/X; locked M enforces them.
  No match allows M and denies S/U. winner=-1 only for NoMatch or allowed no-match.
- Decision.reason is Allow on every allowed access, NoMatch on denied no-match,
  Partial on partial coverage, and Permission on a fully matched permission denial.
- MPRV only changes M data accesses to MPP. Instruction fetch uses issuer mode.
  All other queries keep issuer mode. Decision.effective records this mode.
- Map returns a sorted, disjoint partition of the union of protection ranges
  for one-byte S-mode accesses. Span permissions are R=1,W=2,X=4; no-match is
  permissions=0,winner=-1. Merge adjacent spans only when permissions AND winner
  match. Empty gaps are not filled. Protection input order cannot affect output.
- Locked cfg bytes keep all their bits. Own locked addr, plus addr[i] when
  cfg[i+1] has both L and TOR, cannot be changed. Other bytes of a cfg CSR still
  change. locked_mask reports all locked CSR bit positions (0xff per locked cfg
  byte, 0x3fffffff for frozen addr), including bits that happen to be unchanged.
- Reserved cfg validation happens AFTER locked-byte preservation, on the whole
  candidate effective CSR value, before any commit or destination-register write.
  An invalid effective write stops that instruction without appending an event.
- CSRRW/CSRRWI always attempt a write, including zero source. CSRRS/CSRRC use
  rs1 REGISTER NUMBER zero to suppress writes; CSRRSI/CSRRCI use zimm zero.
  A nonzero rs1 containing zero still attempts a write. Read source before rd;
  return old CSR in rd unless rd=0. requested is the result of the raw read/modify/
  write before lock masking or pmpaddr/mstatus masking. On suppressed writes it
  equals before. after is the effective stored CSR. Every successful CSR,
  including pure reads and ignored writes, appends an event and Map snapshot.

Replay and errors
- LUI,ADDI,ANDI,ORI,SLLI are normal RV32I forms. FENCE is a no-op. All six CSR
  operations are supported. Decoding uses the existing production structure,
  without pseudo-instruction promotion or assembly-string parsing. Do not use
  inst_fetch with a host pointer: read supplied bytes within their bounds.
- Only 32-bit little-endian instructions are accepted. Stop reasons are
  diagnostic='length' for compressed/long/truncated encodings, 'decode' for an
  illegal 32-bit opcode, 'unsupported' for an otherwise decoded unsupported op,
  'csr' for unsupported CSR, 'reserved' for invalid effective CSR writes.
  Decode from offset0; no branches or execution of memory instructions.
- On stop complete=false, stop_offset is the failing byte offset; final and events
  contain exactly the committed prefix. initial_spans is always Map(initial).
  Empty code completes with no events. On success complete=true, stop_offset is
  code.size(), diagnostic empty. A fresh call has no state from previous calls.
  All results own their data and inputs stay unchanged. Resource failure may
  propagate std::bad_alloc; do not turn it into a successful report.
