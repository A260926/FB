/*
    examples/bank_cfg.cpp

    Command line:
        bank_cfg <fixed-rom-16KiB> <bank-0-16KiB> [bank-1 ...] \
                 <entry-hex-or-dec> <initial-bank>

    The last two arguments are always the ROM entry (e.g. 0xC000) and the
    initial bank number; every argument in between is a 16 KiB bank image in
    bank order (1, 2, 4, 8 or 16 images).

    The program runs the static bank-aware analysis and prints the readable
    nodes, edges and pending reasons, followed by the stable summary line
    consumed by task_support/run.sh:
        BANK_CFG_DEMO complete=<0|1> nodes=<n> edges=<e>
*/

#include "analysis/bank_cfg.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {

std::string hex4(uint16_t v) {
    char buf[6];
    std::snprintf(buf, sizeof(buf), "%04X", static_cast<unsigned>(v));
    return std::string(buf);
}

std::string hex2(uint8_t v) {
    char buf[4];
    std::snprintf(buf, sizeof(buf), "%02X", static_cast<unsigned>(v));
    return std::string(buf);
}

std::string cellText(const bankcfg::AbstractCell& c) {
    if (!c.known) return "?";
    char buf[4];
    std::snprintf(buf, sizeof(buf), "%02X", static_cast<unsigned>(c.value));
    return std::string(buf);
}

std::string stateText(const bankcfg::AbstractState& s) {
    std::string out = "A=" + cellText(s.a) + " X=" + cellText(s.x) +
                      " Y=" + cellText(s.y) + " N=" + cellText(s.n) +
                      " Z=" + cellText(s.z) + " C=" + cellText(s.c);
    std::string zp;
    for (std::size_t i = 0; i < bankcfg::kZpSize; ++i) {
        if (s.zp[i].known) {
            char buf[8];
            std::snprintf(buf, sizeof(buf), " %02X=%02X",
                          static_cast<unsigned>(i),
                          static_cast<unsigned>(s.zp[i].value));
            zp += buf;
        }
    }
    if (!zp.empty()) out += " ZP[" + zp + " ]";
    return out;
}

std::string stackText(const std::vector<uint16_t>& stk) {
    if (stk.empty()) return "[]";
    std::string out = "[";
    for (std::size_t i = 0; i < stk.size(); ++i) {
        if (i) out += ",";
        out += "$" + hex4(stk[i]);
    }
    out += "]";
    return out;
}

} /* namespace */

int main(int argc, char** argv) {
    if (argc < 5) {
        std::cerr << "usage: " << (argc > 0 ? argv[0] : "bank_cfg")
                  << " <fixed.bin> <bank0.bin> [bankN.bin ...]"
                     " <entry> <initial-bank>\n";
        return 2;
    }

    const std::string fixed_path = argv[1];
    const std::string entry_arg = argv[argc - 2];
    const std::string bank_arg = argv[argc - 1];
    std::vector<std::string> bank_paths;
    for (int i = 2; i + 2 < argc; ++i) {
        bank_paths.emplace_back(argv[i]);
    }
    if (bank_paths.empty()) {
        std::cerr << "at least one 16 KiB bank image is required\n";
        return 2;
    }

    bankcfg::MemoryImage image;
    std::string error;
    if (!bankcfg::readRawImageFile(fixed_path, image.fixed, error)) {
        std::cerr << error << "\n";
        return 2;
    }
    for (const std::string& path : bank_paths) {
        std::vector<uint8_t> bank;
        if (!bankcfg::readRawImageFile(path, bank, error)) {
            std::cerr << error << "\n";
            return 2;
        }
        image.banks.push_back(std::move(bank));
    }

    char* end = nullptr;
    unsigned long entry = std::strtoul(entry_arg.c_str(), &end, 0);
    if (end == entry_arg.c_str() || entry > 0xFFFFul || entry < 0xC000ul) {
        std::cerr << "entry must be a ROM address in $C000-$FFFF, got '"
                  << entry_arg << "'\n";
        return 2;
    }
    unsigned long initial_bank = std::strtoul(bank_arg.c_str(), &end, 0);
    if (end == bank_arg.c_str() || initial_bank > 15ul) {
        std::cerr << "initial bank must be a number 0..15, got '"
                  << bank_arg << "'\n";
        return 2;
    }

    bankcfg::Options options;
    options.entry = static_cast<uint16_t>(entry);
    options.initial_bank = static_cast<uint8_t>(initial_bank);
    /* All zero-page bytes and A/X/Y/N/Z/C start unknown unless the library
       caller supplies known markers; the demo passes none. */

    const bankcfg::AnalyzeResult result = bankcfg::analyzeBankCfg(image, options);

    std::cout << "BANK_CFG_DEMO fixed_bytes=" << image.fixed.size()
              << " bank_count=" << image.banks.size()
              << " entry=$" << hex4(options.entry)
              << " initial_bank=" << static_cast<unsigned>(options.initial_bank)
              << "\n";

    for (const bankcfg::Node& n : result.nodes) {
        std::cout << "NODE #" << n.id
                  << " bank=" << n.bank
                  << " pc=$" << hex4(n.pc)
                  << " retstack=" << stackText(n.return_stack)
                  << " " << (n.mnemonic.empty() ? "?" : n.mnemonic)
                  << " len=" << static_cast<unsigned>(n.length);
        std::cout << " bytes=";
        for (const bankcfg::ByteOrigin& o : n.encoding) {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%02X",
                          static_cast<unsigned>(o.byte));
            std::cout << buf << ' ';
        }
        std::cout << " origins=";
        for (const bankcfg::ByteOrigin& o : n.encoding) {
            if (o.in_fixed) {
                std::cout << "FIXED+$" << hex4(static_cast<uint16_t>(o.file_offset))
                          << ' ';
            } else {
                std::cout << "BANK" << o.bank_index << "+$"
                          << hex4(static_cast<uint16_t>(o.file_offset)) << ' ';
            }
        }
        std::cout << "entry_state{" << stateText(n.state) << "}";
        std::cout << " path_edges=[";
        for (std::size_t i = 0; i < n.path_edges.size(); ++i) {
            if (i) std::cout << ',';
            std::cout << '#' << n.path_edges[i];
        }
        std::cout << "]";
        if (n.decode_failed) std::cout << " DECODE_FAILED";
        std::cout << "\n";
    }

    for (const bankcfg::Edge& e : result.edges) {
        std::cout << "EDGE #" << e.id
                  << " #" << e.from << " -> #" << e.to
                  << " " << bankcfg::edgeKindName(e.kind);
        if (e.kind == bankcfg::EdgeKind::Call ||
            e.kind == bankcfg::EdgeKind::Return) {
            std::cout << " ra=$" << hex4(e.return_address);
        }
        if (e.kind == bankcfg::EdgeKind::BankSwitch) {
            std::cout << " bank " << e.old_bank << "-> " << e.new_bank;
        }
        if (e.address != 0 || e.kind != bankcfg::EdgeKind::Sequential) {
            std::cout << " addr=$" << hex4(e.address);
        }
        if (!e.note.empty()) std::cout << " | " << e.note;
        std::cout << "\n";
    }

    for (const bankcfg::Issue& iss : result.issues) {
        std::cout << "PENDING " << bankcfg::issueKindName(iss.kind)
                  << " bank=" << iss.bank
                  << " pc=$" << hex4(iss.pc)
                  << " opcode=$" << hex2(iss.opcode)
                  << " | " << iss.reason << "\n";
    }

    std::cout << "BANK_CFG_DEMO complete=" << (result.complete ? 1 : 0)
              << " nodes=" << result.nodes.size()
              << " edges=" << result.edges.size() << "\n";

    /* The demo image is expected to analyse cleanly; still return 0 as long
       as the report was produced (pending items are reported, not crashes). */
    return 0;
}
