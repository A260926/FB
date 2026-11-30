ELF Reader
==========

About
-----

This library is for reading ELF files using the Go programming language. Go's
standard library already includes ELF-related functions, but these do not
include some useful functionality for displaying or accessing some aspects of
ELF files out-of-the-box.

This library supports both big and little-endian 32- and 64-bit ELF files. You
can specifically read 32-bit files by calling `ParseELF32File(...)`, or 64-bit
files by `ParseELF64File(...)`, or either type of file using
`ParseELFFile(...)`. If you use the generic `ParseELFFile(...)` function, then
you can either use the returned `ELFFile` interface directly, or use type
assertions to retrieve a 32-bit `*ELF32File` or a 64-bit `*ELF64File`.

Usage
-----

The following example shows how this library can be used to output section
names to standard output. For a more complete example of how to read
information from an ELF file, see the command-line tool at
`elf_view/elf_view.go`.

```go
import (
	"fmt"
	"github.com/yalue/elf_reader"
	"os"
)

func main() {
	// Print the section names in /bin/bash. This code will work on both 32-bit
	// and 64-bit systems.
	raw, e := os.ReadFile("/bin/bash")
	if e != nil {
		fmt.Printf("Failed reading /bin/bash: %s\n", e)
		return
	}
	elf, e := elf_reader.ParseELFFile(raw)
	if e != nil {
		fmt.Printf("Failed parsing ELF file: %s\n", e)
		return
	}
	count := elf.GetSectionCount()
	for i := uint16(0); i < count; i++ {
		if i == 0 {
			fmt.Printf("Section 0: NULL section (no name)\n")
			continue
		}
		name, e := elf.GetSectionName(uint16(i))
		if e != nil {
			fmt.Printf("Failed getting section %d name: %s\n", i, e)
			continue
		}
		fmt.Printf("Section %d name: %s\n", i, name)
	}
}
```

Exception Edges
---------------

For 64-bit ELF files, the package can recover the exception-handling edges
used when reconstructing a C++ binary's control flow:

```go
raw, e := os.ReadFile("libexample.so")
// if e != nil { ... }
file, e := elf_reader.ParseELF64File(raw)
// if e != nil { ... }
index, e := elf_reader.ReadExceptionEdges(file)
// if e != nil { ... }
edges, e := index.Lookup(0x1010, false) // an instruction address
```

`ReadExceptionEdges` reads `.eh_frame` (CIE and FDE records, including the
`z`, `P`, `L`, and `R` augmentations) and each referenced
`.gcc_except_table` language-specific data area. It does not execute a
personality routine, unwind a stack, or evaluate call-frame instructions;
those are skipped by record length. Supported inputs are ELF64 ET_EXEC or
ET_DYN files with a section table, in either byte order, with DWARF32-length
`.eh_frame` records.

Each `ExceptionEdge` describes one protected call-site interval with a
half-open `[Start, End)` range in the file's own address coordinates. A
non-zero `LandingPad` is where control transfers; zero means the exception
propagates out of the function. `Actions` lists the catch and cleanup actions
in their original order, with the resolved typeinfo address for each catch
(a zero `TypeInfo` on a catch is a catch-all). `LSDAOffset`, `CallSiteOffset`,
and `ActionOffset` are absolute offsets into the original file, as is each
`ExceptionAction.Offset`.

`Lookup` takes either an instruction address (`returnAddress` false) or a call
return address (`returnAddress` true, which subtracts one before matching). A
zero return address is an error. The returned edges copy their action data, so
they remain valid if the input buffer is later modified.

There is a convenience wrapper at `examples/exception_edges`, whose `Read`
function parses the raw bytes and returns the resulting index.
