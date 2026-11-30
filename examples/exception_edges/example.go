// Package checkedexample exposes a small convenience wrapper around the
// exception-edge reader. It exists so that a fixed consumer can exercise the
// library through an importable package rather than by rebuilding the ELF
// parsing itself.
package checkedexample

import (
	elf_reader "github.com/yalue/elf_reader"
)

// Read parses raw as an ELF64 file and returns the exception edges described
// by its .eh_frame and .gcc_except_table sections.
func Read(raw []byte) (*elf_reader.ExceptionIndex, error) {
	file, e := elf_reader.ParseELF64File(raw)
	if e != nil {
		return nil, e
	}
	return elf_reader.ReadExceptionEdges(file)
}
