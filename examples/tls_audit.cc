// Example: read-only TLS relocation audit for elf-parser.
//
// Build (from the repository root, as task_support/run.sh target does):
//   c++ -std=c++11 -O0 -I. -Itask_support/vendor \
//       examples/tls_audit.cc elf_parser.o tls_audit.o -o tls_audit_demo
//
// The example generates the same ELF64 little-endian x86-64 ET_DYN fixture
// used by the contract suite (a PT_TLS block with memsz=64, align=16 and
// p_vaddr=0x5080, a TLS cell at block offset 8 with size 8, and GD/IE relas
// carrying addend 2), runs elf_parser::audit_tls with an explicit binding,
// prints the GD/IE audit results and the mixed-provider rejection, and
// verifies the expected coordinates independently. It never patches the file
// and never executes any ELF instruction.

#include "../tls_audit.hpp"
#include "../elf_parser.hpp"
#include "../task_support/fixture.hpp"

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

using namespace elf_parser;

namespace {

int g_failures = 0;

void check(bool cond, const std::string &what) {
    std::cout << (cond ? "  [ok] " : "  [FAIL] ") << what << "\n";
    if (!cond)
        ++g_failures;
}

std::string tp_str(const TlsAccess &a) {
    if (!a.has_tp_offset)
        return std::string("<no static base>");
    return std::to_string(a.tp_offset);
}

void print_access(const TlsAccess &a) {
    std::cout << "  " << a.model
              << " requester=" << a.requester
              << " provider=" << a.provider
              << " target=0x" << std::hex << a.target << std::dec
              << " module_id=" << a.module_id
              << " tls_offset=" << a.tls_offset
              << " tp_offset=" << tp_str(a)
              << " loc=section " << a.section << " record " << a.index
              << "\n";
}

void print_diagnostic(const TlsDiagnostic &d) {
    std::cout << "  DIAG module=" << d.module
              << " code=" << d.code
              << " loc=section " << d.section << " record " << d.index
              << " detail=" << d.detail << "\n";
}

// The API.md worked coordinate example, independently recomputed here:
//   provider module_id=7, PT_TLS memsz=64, p_vaddr=0x5080, p_align=16,
//   tp_base=-64 (block first byte at TP-relative -64; -64 mod 16 == 0),
//   symbol st_value=8, st_size=8, relocation addend=2.
//   block offset = 8 + 2 = 10
//   TP offset    = -64 + 10 = -54
void demo_normal_pair() {
    const std::string path = ".task-build/tls-audit-demo.elf";
    fixture::save(path, fixture::tls());

    std::string path_lvalue = path;
    Elf_parser image(path_lvalue);

    std::vector<TlsInput> inputs;
    inputs.push_back(TlsInput{"demo", &image, 7, true, -64});

    // Explicit caller-selected binding: the RELA section 4 has sh_link=3
    // (.symtab); symbol 1 is "tls_cell". Both GD slots and the IE slot use
    // that same table identity.
    std::vector<TlsBinding> bindings;
    bindings.push_back(TlsBinding{"demo", 3, 1, "demo", 3, 1});

    std::cout << "== TLS audit (normal aligned GD+IE fixture) ==\n";
    TlsReport report = audit_tls(inputs, bindings);
    std::cout << "accesses=" << report.accesses.size()
              << " diagnostics=" << report.diagnostics.size() << "\n";
    for (size_t i = 0; i < report.accesses.size(); ++i)
        print_access(report.accesses[i]);
    for (size_t i = 0; i < report.diagnostics.size(); ++i)
        print_diagnostic(report.diagnostics[i]);

    check(report.diagnostics.empty(), "normal fixture has no diagnostics");
    check(report.accesses.size() == 2, "one GD pair plus one IE reference");
    if (report.accesses.size() == 2) {
        const TlsAccess &gd = report.accesses[0];
        const TlsAccess &ie = report.accesses[1];
        check(gd.model == "GD" && ie.model == "IE", "models are GD then IE (sorted)");
        check(gd.target == 0x5000 && ie.target == 0x5010,
              "GD target is DTPMOD slot 0x5000, IE target is 0x5010");
        for (size_t i = 0; i < report.accesses.size(); ++i) {
            const TlsAccess &a = report.accesses[i];
            check(a.provider == "demo", "provider is the explicit module 'demo'");
            check(a.module_id == 7, "independent module_id is 7");
            check(a.tls_offset == 10, "block offset is st_value 8 + addend 2 = 10");
            check(a.has_tp_offset && a.tp_offset == -54,
                  "negative TP offset is tp_base -64 + 10 = -54");
        }
        check(gd.section == 4 && gd.index == 0, "GD result located at DTPMOD record (4,0)");
        check(ie.section == 4 && ie.index == 2, "IE result located at TPOFF record (4,2)");
        check(gd.module_id == ie.module_id && gd.tls_offset == ie.tls_offset &&
              gd.tp_offset == ie.tp_offset,
              "same binding GD and IE point at the same logical TLS location");
    }

    // The raw getters remain available and unchanged by the audit.
    check(image.get_segments().size() == 2, "get_segments still returns the raw segments");
    check(image.get_symbols()[1].symbol_value == 8, "raw symbol st_value stays 8");
    check(image.get_relocations().size() == 3, "raw relocations stay at three records");
}

// Same symbol name and same numeric offset in a different module id must be
// rejected as mixed-provider for the GD pair; the independent IE still explains.
void demo_mixed_provider() {
    const std::string mixed_path = ".task-build/tls-audit-mixed.elf";
    const std::string provider_path = ".task-build/tls-audit-provider.elf";
    fixture::save(mixed_path, fixture::tls(true));       // DTPOFF uses symbol 2 (same name/value)
    fixture::save(provider_path, fixture::tls(false, true));

    std::string mp = mixed_path, pp = provider_path;
    Elf_parser requester(mp);
    Elf_parser provider(pp);

    std::vector<TlsInput> inputs;
    inputs.push_back(TlsInput{"one", &requester, 7, true, -64});
    inputs.push_back(TlsInput{"two", &provider, 9, true, -128});

    std::vector<TlsBinding> bindings;
    bindings.push_back(TlsBinding{"one", 3, 1, "one", 3, 1});
    bindings.push_back(TlsBinding{"one", 3, 2, "two", 3, 1});

    std::cout << "\n== TLS audit (GD slots bound to different modules) ==\n";
    TlsReport report = audit_tls(inputs, bindings);
    std::cout << "accesses=" << report.accesses.size()
              << " diagnostics=" << report.diagnostics.size() << "\n";
    for (size_t i = 0; i < report.accesses.size(); ++i)
        print_access(report.accesses[i]);
    for (size_t i = 0; i < report.diagnostics.size(); ++i)
        print_diagnostic(report.diagnostics[i]);

    check(report.diagnostics.size() == 1, "exactly one diagnostic");
    if (report.diagnostics.size() == 1) {
        const TlsDiagnostic &d = report.diagnostics[0];
        check(d.code == "mixed-provider" && d.module == "one" &&
              d.section == 4 && d.index == 0,
              "mixed-provider located at the DTPMOD record (one,4,0)");
    }
    check(report.accesses.size() == 1 && report.accesses[0].model == "IE" &&
          report.accesses[0].tp_offset == -54,
          "the valid IE reference is still published with TP offset -54");
}

} // namespace

int main() {
    demo_normal_pair();
    demo_mixed_provider();

    if (g_failures != 0) {
        std::cerr << "TLS_AUDIT_DEMO_FAILED checks=" << g_failures << "\n";
        return 1;
    }
    std::cout << "\nTLS_AUDIT_DEMO_OK gd_ie_coordinates_verified\n";
    return 0;
}
