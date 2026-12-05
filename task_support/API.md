New public header: tls_audit.hpp, namespace elf_parser. It may forward declare Elf_parser.

```cpp
struct TlsInput {
  std::string name; Elf_parser* image;
  uint64_t module_id; bool has_static; int64_t tp_base;
};
struct TlsBinding {
  std::string requester; uint32_t symbol_table, symbol;
  std::string provider; uint32_t provider_table, provider_symbol;
};
struct TlsAccess {
  std::string requester, provider, model; // model is GD or IE
  uint64_t target, module_id, tls_offset;
  bool has_tp_offset; int64_t tp_offset;
  uint32_t section, index;
};
struct TlsDiagnostic {
  std::string module, code;
  uint32_t section, index;
  std::string detail;
};
struct TlsReport {
  std::vector<TlsAccess> accesses;
  std::vector<TlsDiagnostic> diagnostics;
};
TlsReport audit_tls(const std::vector<TlsInput>&, const std::vector<TlsBinding>&);
```

section/index locate the relocation section and its original zero-based record index.
For a GD pair use the DTPMOD record as its result/diagnostic location. An unpaired
DTPOFF locates itself. Each input module's records are ordered by section and index.
Accesses and diagnostics are individually sorted by input module order, section,
index, then code (diagnostics). Preserve two valid uses with the same logical cell.
A record with several problems has one diagnostic, first applicable code in:
duplicate, pair, unresolved, symbol, mixed-provider, tls-range, target, needs-static,
arithmetic. Invalid symbol indices, wrong symbol type/section/name, or a nonzero
DTPMOD addend use symbol. A zero-symbol TPOFF also uses symbol.

static-layout uses section=index=UINT32_MAX, one diagnostic per affected module,
ordered by input module order. Invalid alignment, overflowing block interval or
intersecting static blocks invalidates that module's supplied static base. GD may
still publish its module/offset with has_tp_offset=false. IE cannot publish without
a valid base. Do not add needs-static for an IE already covered by its module's
static-layout diagnostic. An explicitly absent base instead yields needs-static.
Static intervals are [tp_base,tp_base+PT_TLS.memsz), using checked signed arithmetic.
Alignment 0 or 1 imposes no extra congruence; otherwise require power of two.

No bytes are patched. Target PT_LOAD selection uses memory intervals, not the TLS
coordinate space. Every byte of the 16-byte GD pair / 8-byte IE slot must be covered
by exactly one identical writable PT_LOAD. Ignore non-LOAD segments. Check filesz <=
memsz and interval arithmetic before use. A symbol's block offset is never its VA.
An all-zero TLS module is valid even if PT_TLS.filesz is zero. Multiple PT_TLS or
invalid needed structural references yield tls-range / symbol diagnostics rather
than dereferencing arbitrary memory. Ordinary non-TLS relocation semantics are not
expanded. File bytes and old getter results stay unchanged.

An aligned example provider has module_id=7, memsz=64, align=16, p_vaddr=0x5080,
tp_base=-64 and symbol st_value=8, st_size=8. With addend=2, its GD access is
(module_id=7,tls_offset=10,tp_offset=-54); IE for the same binding is also -54.
The result differs if an equally named symbol at offset 8 belongs to module_id=9.
This is an offline audit policy for GD double slots and IE slots, not a claim that
all possible ELF TLS instruction sequences are supported.
