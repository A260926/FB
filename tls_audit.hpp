// MIT License

// Read-only TLS relocation audit entry point for elf-parser.
//
// The audit checks the x86-64 GD double-slot pairing (R_X86_64_DTPMOD64 /
// R_X86_64_DTPOFF64) and IE thread-pointer offsets (R_X86_64_TPOFF64) using
// caller-selected explicit bindings. It never patches bytes, never executes
// file instructions, and never opens a second copy of the ELF: every structural
// read goes through the supplied Elf_parser object's retained mapping and file
// size.
//
// Coordinate spaces are kept distinct:
//   * Elf64_Sym::st_value of a TLS symbol is an offset inside the PROVIDER
//     module's PT_TLS block (block-relative).
//   * Elf64_Rela::r_offset is a virtual address in the INITIATOR module where
//     the result is stored.
// The two are never substituted for one another.

#ifndef H_TLS_AUDIT
#define H_TLS_AUDIT

#include <cstdint>
#include <string>
#include <vector>

namespace elf_parser {

class Elf_parser;

struct TlsInput {
    std::string name;
    Elf_parser* image;
    uint64_t module_id;
    bool has_static;
    int64_t tp_base;
};

struct TlsBinding {
    std::string requester;
    uint32_t symbol_table;
    uint32_t symbol;
    std::string provider;
    uint32_t provider_table;
    uint32_t provider_symbol;
};

struct TlsAccess {
    std::string requester, provider, model; // model is GD or IE
    uint64_t target, module_id, tls_offset;
    bool has_tp_offset;
    int64_t tp_offset;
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

// Validates inputs/bindings and performs the offline audit. Throws
// std::invalid_argument for duplicate module names/ids, duplicate binding
// keys, or bindings referencing modules that are not present in inputs.
TlsReport audit_tls(const std::vector<TlsInput>& inputs,
                    const std::vector<TlsBinding>& bindings);

} // namespace elf_parser

#endif // H_TLS_AUDIT
