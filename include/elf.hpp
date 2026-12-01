#pragma once

// C++ libs
#include <cstdint>
#include <array>
#include <vector>
#include <fstream>
#include <cstdlib>
#include <algorithm>
#include <iomanip>
#include <cstddef>
#include <limits>
#include <string_view>

// C (linux) libs
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

// Custom libs
#include "elf_header.hpp"
#include "elf_program_header.hpp"
#include "elf_section_header.hpp"

namespace elf
{

    //     Relocatable File                       Loadable File
    // +----------------------+             +----------------------+
    // |      ELF_HEADER      |             |      ELF_HEADER      |
    // +----------------------+             +----------------------+
    // | Program Header table |             | Program Header table |
    // |      (otpional)      |             +----------------------+
    // +----------------------+             |      Segment 1       |
    // |      Section 1       |             +----------------------+
    // +----------------------+             |      Segment 2       |
    // |      Section 2       |             +----------------------+
    // |         ...          |             +----------------------+
    // +----------------------+             | Section Header Table |
    // |      Section N       |             |      (otpional)      |
    // +----------------------+             +----------------------+
    // | Section Header Table |
    // +----------------------+

    class ELF
    {
    private:
        // The file image outlives the constructor; mmap is kept for the
        // lifetime of the object so callers may read PT_LOAD bytes later.
        void* image = nullptr;
        std::size_t image_size = 0;
        bool image_owned = false;

        void release()
        {
            if (image_owned && image != nullptr)
                munmap(image, image_size);
            image = nullptr;
            image_size = 0;
            image_owned = false;
        }

        // Read a contiguous byte range at a virtual address from the
        // non-overlapping PT_LOAD segments. Bytes between p_filesz and p_memsz
        // (the zero-filled tail) read as zero. Returns false when any byte in
        // the range is not backed by a PT_LOAD segment or is outside the file
        // when it must come from the file.
        bool read_load(uint64_t address, std::size_t width, std::vector<std::uint8_t>& out) const
        {
            out.assign(width, 0);
            if (width == 0) return true;
            if (!program_header_table.is_valid()) return false;
            if (address > std::numeric_limits<std::uint64_t>::max() - width) return false;
            const std::uint64_t end = address + width;

            std::size_t covered = 0;
            for (const auto& ph : program_header_table.entries())
            {
                if (ph.type() != static_cast<std::uint32_t>(elf_program_header::ELF_Program_Header_Type::PT_LOAD))
                    continue;
                const std::uint64_t seg_start = ph.vaddr();
                if (ph.memsz() > std::numeric_limits<std::uint64_t>::max() - seg_start)
                    return false;
                const std::uint64_t seg_end = seg_start + ph.memsz();
                if (address >= seg_end || end <= seg_start) continue;

                const std::uint64_t from = std::max(address, seg_start);
                const std::uint64_t to = std::min(end, seg_end);
                for (std::uint64_t va = from; va < to; ++va)
                {
                    const std::uint64_t delta = va - seg_start;
                    const std::size_t index = static_cast<std::size_t>(va - address);
                    if (delta < ph.filesz())
                    {
                        // File-backed byte.
                        if (ph.offset() > std::numeric_limits<std::uint64_t>::max() - delta)
                            return false;
                        const std::uint64_t file_off = ph.offset() + delta;
                        if (file_off >= image_size)
                            return false;
                        out[index] = static_cast<const std::uint8_t*>(image)[file_off];
                    }
                    else
                    {
                        // p_filesz..p_memsz tail is defined to be zero.
                        out[index] = 0;
                    }
                    ++covered;
                }
            }
            return covered == width;
        }

    public:
        elf_header::ELF_Header header;
        elf_program_header::ELF_Program_Header_Table program_header_table;
        elf_section_header::ELF_Section_Header_Table section_header_table;

        ELF(std::string_view elf_file_path)
        {
            int elf_fd = -1;
            std::size_t size = 0;
            void* elf_file = nullptr;

            // Open the ELF file
            elf_fd = open(elf_file_path.data(), O_RDONLY);
            if (elf_fd < 0) return;

            // Get ELF file size
            struct stat sb;
            if (fstat(elf_fd, &sb) != 0 || sb.st_size <= 0)
            {
                close(elf_fd);
                return;
            }
            size = static_cast<std::size_t>(sb.st_size);

            // Memory Map ELF file
            elf_file = mmap(
                nullptr,
                size,
                PROT_READ,
                MAP_PRIVATE,
                elf_fd,
                0
            );
            close(elf_fd);
            if (elf_file == MAP_FAILED) return;

            image = elf_file;
            image_size = size;
            image_owned = true;

            // Start reading

            // Read ELF Header (needs at least the 64-byte LP64 header frame).
            if (size < 64)
            {
                release();
                return;
            }
            header = elf_header::ELF_Header(static_cast<std::byte*>(elf_file), size);

            // Read ELF Program Header Table
            program_header_table = elf_program_header::ELF_Program_Header_Table(
                header, static_cast<const std::byte*>(elf_file), size);

            // Read ELF Section Header Table
            //section_header_table = ELF_Section_Header_Table(static_cast<std::byte*>(elf_file));
        }

        ELF(const ELF&) = delete;
        ELF& operator=(const ELF&) = delete;

        ~ELF()
        {
            release();
        }

        // Owning file hold / bounded PT_LOAD virtual-address reads, exposed to
        // the production analysis path in src/rtti_inspect.cpp.
        bool loaded() const { return image_owned && image != nullptr; }
        std::size_t file_size() const { return image_size; }

        bool read_virtual(uint64_t address, std::size_t width, std::vector<std::uint8_t>& out) const
        {
            return read_load(address, width, out);
        }

        bool read_file(uint64_t offset, std::size_t width, std::vector<std::uint8_t>& out) const
        {
            out.assign(width, 0);
            if (offset > image_size || width > image_size - offset) return false;
            if (width == 0) return true;
            const auto* bytes = static_cast<const std::uint8_t*>(image) + offset;
            std::copy(bytes, bytes + width, out.begin());
            return true;
        }
    };
}
