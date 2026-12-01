#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "elf_types.hpp"
#include "elf_header.hpp"

namespace elf_program_header
{
    enum class ELF_Program_Header_Type : std::uint32_t
    {
        PT_NULL = 0,        // Unused program header table entry
        PT_LOAD = 1,        // Loadable segment
        PT_DYNAMIC = 2,     // Dynamic linking information
        PT_INTERP = 3,      // Interpreter pathname
        PT_NOTE = 4,        // Auxiliary information
        PT_SHLIB = 5,       // Reserved
        PT_PHDR = 6,        // Program header table
        PT_TLS = 7,         // Thread-local storage
        PT_LOOS = 0x60000000,
        PT_HIOS = 0x6FFFFFFF,
        PT_LOPROC = 0x70000000,
        PT_HIPROC = 0x7FFFFFFF,
    };

    class ELF_Program_Header
    {
    private:
        elf_types::Elf64_Word p_type;      /* Type of segment */
        elf_types::Elf64_Word p_flags;     /* Segment attributes */
        elf_types::Elf64_Off p_offset;     /* Offset in file */
        elf_types::Elf64_Addr p_vaddr;     /* Virtual address in memory */
        elf_types::Elf64_Addr p_paddr;     /* Reserved */
        elf_types::Elf64_Xword p_filesz;   /* Size of segment in file */
        elf_types::Elf64_Xword p_memsz;    /* Size of segment in memory */
        elf_types::Elf64_Xword p_align;    /* Alignment of segment */
    public:
        ELF_Program_Header() = default;

        // ELF64 program header entries are 56 bytes on disk; the fixed field
        // order is defined by the LP64 ELF specification. The cursor is taken
        // by value so the caller's own stride advance stays authoritative.
        ELF_Program_Header(const std::byte* cursor)
        {
            p_type = elf_types::Elf64_Word(cursor);
            p_flags = elf_types::Elf64_Word(cursor);
            p_offset = elf_types::Elf64_Off(cursor);
            p_vaddr = elf_types::Elf64_Addr(cursor);
            p_paddr = elf_types::Elf64_Addr(cursor);
            p_filesz = elf_types::Elf64_Xword(cursor);
            p_memsz = elf_types::Elf64_Xword(cursor);
            p_align = elf_types::Elf64_Xword(cursor);
        }

        std::uint32_t type() const { return p_type.value(); }
        std::uint32_t flags() const { return p_flags.value(); }
        std::uint64_t offset() const { return p_offset.value(); }
        std::uint64_t vaddr() const { return p_vaddr.value(); }
        std::uint64_t paddr() const { return p_paddr.value(); }
        std::uint64_t filesz() const { return p_filesz.value(); }
        std::uint64_t memsz() const { return p_memsz.value(); }
        std::uint64_t align() const { return p_align.value(); }
    };

    class ELF_Program_Header_Table
    {
    private:
        std::vector<ELF_Program_Header> program_headers;
        bool valid = false;
    public:
        static constexpr std::size_t entry_size = 56;

        ELF_Program_Header_Table() = default;

        ELF_Program_Header_Table(const elf_header::ELF_Header& elf_header, const std::byte* elf_file, std::size_t size)
        {
            if (elf_file == nullptr) return;
            const std::uint64_t phoff = elf_header.phoff();
            const std::uint64_t count = elf_header.phnum();
            const std::uint64_t stride = elf_header.phentsize() == 0
                ? entry_size
                : elf_header.phentsize();
            if (count == 0) { valid = true; return; }
            if (phoff > size) return;
            // phoff + count * stride must not overflow and must stay in file.
            const std::uint64_t remaining = size - phoff;
            if (stride > remaining || count > remaining / stride) return;

            program_headers.reserve(static_cast<std::size_t>(count));
            const std::byte* cursor = elf_file + phoff;
            for (std::uint64_t i = 0; i < count; ++i)
            {
                program_headers.emplace_back(cursor);
                cursor += stride;
            }
            valid = true;
        }

        bool is_valid() const { return valid; }
        std::size_t count() const { return program_headers.size(); }
        const ELF_Program_Header& at(std::size_t index) const { return program_headers.at(index); }
        const std::vector<ELF_Program_Header>& entries() const { return program_headers; }
    };
}
