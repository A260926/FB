package pe

import (
	"bytes"
	"encoding/binary"
)

// Synthetic, inert PE32/PE32+ images used by the layout contract tests.
//
// Everything here is constructed from literals: no host executable is read and
// no bytes are executed. Tests derive expected coordinates from these builder
// fields rather than from LayoutReport.

// synthImage is the physical image plus the builder's own placement record.
type synthImage struct {
	wide         bool
	imageBase    uint64
	fileAlign    uint32
	sectionAlign uint32
	entryRVA     uint32

	names []string
	sizes []uint32 // SizeOfRawData == VirtualSize per section
	raw   []uint32
	rva   []uint32
	image []byte

	headerSize  uint32
	sizeOfImage uint32

	importDescRVA uint32
	importDescSec int
	lookupRVA     uint32
	lookupSec     int
	ftRVA         uint32
	ftsSec        int
	dllNameRVA    uint32
	dllNameSec    int
	hintNameRVAs  []uint32
	hintNameSecs  []int
	importNames   []string
	importOrds    []uint16
	oftZero       bool

	relocDirRVA uint32
	relocDirLen uint32
	relocSec    int
	relocSites  []synthSite // non-padding entries, in table order
}

type synthSite struct {
	siteRVA       uint32
	siteSection   int
	targetSec     int
	targetOff     uint32
	targetRVA     uint32 // absolute RVA stored value points at
	entryPhysical uint32 // physical offset of the 2-byte entry
}

type synthOptions struct {
	wide         bool
	fileAlign    uint32
	sectionAlign uint32
	entryRVA     uint32
	sections     []string // default: .data .idata .names .iat .reloc
	imports      bool
	importNames  []string
	importOrds   []uint16
	oftZero      bool
	// relocs: pairs of (target section index, offset inside) plus site section.
	relocs []synthRelocSpec
	// mutate lets a test corrupt the finished bytes for rejection cases.
	mutate func([]byte)
}

type synthRelocSpec struct {
	siteSection int
	siteOff     uint32
	targetSec   int
	targetOff   uint32
}

func buildSynth(o synthOptions) *synthImage {
	if o.fileAlign == 0 {
		o.fileAlign = 0x200
	}
	if o.sectionAlign == 0 {
		o.sectionAlign = 0x200
	}
	if len(o.sections) == 0 {
		o.sections = []string{".data", ".idata", ".names", ".iat", ".reloc"}
	}
	s := &synthImage{
		wide: o.wide, fileAlign: o.fileAlign, sectionAlign: o.sectionAlign,
		entryRVA: o.entryRVA, names: o.sections,
	}
	s.imageBase = 0x400000
	optSize := uint16(224)
	entryWidth := uint32(4)
	if o.wide {
		s.imageBase = 0x140000000
		optSize = 240
		entryWidth = 8
	}
	nsec := len(o.sections)
	s.sizes = make([]uint32, nsec)
	// One page of raw data per section keeps every object well inside bounds.
	for i := range s.sizes {
		s.sizes[i] = 0x200
	}

	headerLen := uint32(0x80) + 4 + 20 + uint32(optSize) + uint32(nsec)*40
	headerSize := align32(headerLen, o.fileAlign)
	s.headerSize = headerSize

	s.raw = make([]uint32, nsec)
	cursor := headerSize
	for i := 0; i < nsec; i++ {
		s.raw[i] = cursor
		cursor += s.sizes[i]
	}
	totalRaw := cursor

	s.rva = make([]uint32, nsec)
	vcursor := align32(s.headerSize, o.sectionAlign)
	for i := 0; i < nsec; i++ {
		s.rva[i] = vcursor
		vcursor += align32(s.sizes[i], o.sectionAlign)
	}
	s.sizeOfImage = align32(vcursor, o.sectionAlign)

	img := make([]byte, totalRaw)
	copy(img, "MZ")
	binary.LittleEndian.PutUint32(img[0x3c:], 0x80)
	copy(img[0x80:], "PE\x00\x00")

	machine := uint16(IMAGE_FILE_MACHINE_I386)
	if o.wide {
		machine = IMAGE_FILE_MACHINE_AMD64
	}
	fh := FileHeader{
		Machine:              machine,
		NumberOfSections:     uint16(nsec),
		SizeOfOptionalHeader: optSize,
		Characteristics:      0x0102,
	}
	var buf bytes.Buffer
	_ = binary.Write(&buf, binary.LittleEndian, fh)
	copy(img[0x84:], buf.Bytes())

	table := 0x98 + int(optSize)
	for i, name := range o.sections {
		j := table + i*40
		copy(img[j:], name)
		binary.LittleEndian.PutUint32(img[j+8:], s.sizes[i])  // VirtualSize
		binary.LittleEndian.PutUint32(img[j+12:], s.rva[i])   // VirtualAddress
		binary.LittleEndian.PutUint32(img[j+16:], s.sizes[i]) // SizeOfRawData
		binary.LittleEndian.PutUint32(img[j+20:], s.raw[i])   // PointerToRawData
		binary.LittleEndian.PutUint32(img[j+36:], 0x40000040) // Characteristics
	}

	// Let callers place payload bytes by section name.
	secOf := func(name string) int {
		for i, n := range o.sections {
			if n == name {
				return i
			}
		}
		return -1
	}

	dirs := [16]DataDirectory{}
	if o.imports {
		di := secOf(".idata")
		if di < 0 {
			panic("synthetic imports need .idata")
		}
		s.importDescSec = di
		s.importDescRVA = s.rva[di]
		s.lookupSec = di
		s.lookupRVA = s.rva[di] + 0x40
		s.ftsSec = di
		s.ftRVA = s.rva[di] + 0x80
		dirs[IMAGE_DIRECTORY_ENTRY_IMPORT] = DataDirectory{VirtualAddress: s.importDescRVA, Size: 40}
		if ni := secOf(".names"); ni >= 0 {
			s.dllNameSec = ni
			s.dllNameRVA = s.rva[ni]
		} else {
			s.dllNameSec = di
			s.dllNameRVA = s.rva[di] + 0x100
		}
		if ii := secOf(".iat"); ii >= 0 {
			// IAT directory covers the FT array in .idata only when it is there;
			// here .iat is a separate declared directory window of its own.
			_ = ii
		}
		dirs[IMAGE_DIRECTORY_ENTRY_IAT] = DataDirectory{VirtualAddress: s.ftRVA, Size: 0}
	}

	// Base relocations.
	if len(o.relocs) > 0 {
		ri := secOf(".reloc")
		if ri < 0 {
			panic("synthetic relocations need .reloc")
		}
		s.relocSec = ri
		s.relocDirRVA = s.rva[ri]
		dirs[IMAGE_DIRECTORY_ENTRY_BASERELOC] = DataDirectory{VirtualAddress: s.relocDirRVA}
	}

	// Optional header.
	if o.wide {
		h := OptionalHeader64{
			Magic: 0x20b, ImageBase: s.imageBase,
			SectionAlignment: o.sectionAlign, FileAlignment: o.fileAlign,
			SizeOfImage: s.sizeOfImage, SizeOfHeaders: s.headerSize,
			AddressOfEntryPoint: o.entryRVA,
			Subsystem:           3, NumberOfRvaAndSizes: 16, DataDirectory: dirs,
		}
		var b bytes.Buffer
		_ = binary.Write(&b, binary.LittleEndian, h)
		copy(img[0x98:], b.Bytes())
	} else {
		h := OptionalHeader32{
			Magic: 0x10b, ImageBase: uint32(s.imageBase),
			SectionAlignment: o.sectionAlign, FileAlignment: o.fileAlign,
			SizeOfImage: s.sizeOfImage, SizeOfHeaders: s.headerSize,
			AddressOfEntryPoint: o.entryRVA,
			Subsystem:           3, NumberOfRvaAndSizes: 16, DataDirectory: dirs,
		}
		var b bytes.Buffer
		_ = binary.Write(&b, binary.LittleEndian, h)
		copy(img[0x98:], b.Bytes())
	}

	// Imports content.
	if o.imports {
		dll := "synthetic.dll"
		nameRaw := s.raw[s.dllNameSec] + (s.dllNameRVA - s.rva[s.dllNameSec])
		copy(img[nameRaw:], append([]byte(dll), 0))

		hintCursor := uint32(len(dll) + 1)
		hintCursor = align32(hintCursor, 2)
		var thunks []uint64
		for _, nm := range o.importNames {
			hr := s.dllNameRVA + hintCursor
			hrOff := nameRaw - s.rva[s.dllNameSec] + hintCursor
			_ = hrOff
			raw := s.raw[s.dllNameSec] + (hr - s.rva[s.dllNameSec])
			binary.LittleEndian.PutUint16(img[raw:], 0)
			copy(img[raw+2:], append([]byte(nm), 0))
			hintCursor += align32(2+uint32(len(nm))+1, 2)
			thunks = append(thunks, uint64(hr))
			s.hintNameRVAs = append(s.hintNameRVAs, hr)
			s.hintNameSecs = append(s.hintNameSecs, s.dllNameSec)
		}
		for _, ord := range o.importOrds {
			flag := uint64(1) << 31
			if o.wide {
				flag = uint64(1) << 63
			}
			thunks = append(thunks, flag|uint64(ord))
		}
		s.importNames = append([]string(nil), o.importNames...)
		s.importOrds = append([]uint16(nil), o.importOrds...)
		s.oftZero = o.oftZero

		writeThunk := func(raw uint32, v uint64) {
			if o.wide {
				binary.LittleEndian.PutUint64(img[raw:], v)
			} else {
				binary.LittleEndian.PutUint32(img[raw:], uint32(v))
			}
		}
		lookupRaw := s.raw[s.lookupSec] + (s.lookupRVA - s.rva[s.lookupSec])
		ftRaw := s.raw[s.ftsSec] + (s.ftRVA - s.rva[s.ftsSec])
		descRaw := s.raw[s.importDescSec] + (s.importDescRVA - s.rva[s.importDescSec])
		oft := s.lookupRVA
		if o.oftZero {
			oft = 0
		}
		binary.LittleEndian.PutUint32(img[descRaw+0:], oft)
		binary.LittleEndian.PutUint32(img[descRaw+12:], s.dllNameRVA)
		binary.LittleEndian.PutUint32(img[descRaw+16:], s.ftRVA)
		for i, t := range thunks {
			writeThunk(lookupRaw+uint32(i)*entryWidth, t)
			writeThunk(ftRaw+uint32(i)*entryWidth, t)
		}
		// IAT directory size covers the FT array including its terminator.
		dirs[IMAGE_DIRECTORY_ENTRY_IAT] = DataDirectory{
			VirtualAddress: s.ftRVA,
			Size:           uint32(len(thunks)+1) * entryWidth,
		}
		writeDirs(img, 0x98, o.wide, dirs)
	}

	// Relocations.
	if len(o.relocs) > 0 {
		relocRaw := s.raw[s.relocSec]
		// Group sites by their original page. Each group becomes one block; a
		// group with an odd count gets an ABSOLUTE pad item.
		type grp struct {
			page  uint32
			sites []int
		}
		var groups []grp
		groupOf := map[uint32]int{}
		for k, r := range o.relocs {
			siteRVA := s.rva[r.siteSection] + r.siteOff
			page := siteRVA &^ 0x0fff
			gi, ok := groupOf[page]
			if !ok {
				gi = len(groups)
				groupOf[page] = gi
				groups = append(groups, grp{page: page})
			}
			groups[gi].sites = append(groups[gi].sites, k)
		}
		defType := byte(IMAGE_REL_BASED_HIGHLOW)
		if o.wide {
			defType = IMAGE_REL_BASED_DIR64
		}
		cursor := relocRaw
		var dirSize uint32
		for _, g := range groups {
			n := len(g.sites)
			blockSize := uint32(8 + 2*n)
			if n%2 != 0 {
				blockSize += 2
			}
			binary.LittleEndian.PutUint32(img[cursor:], g.page)
			binary.LittleEndian.PutUint32(img[cursor+4:], blockSize)
			entry := cursor + 8
			for _, k := range g.sites {
				r := o.relocs[k]
				siteRVA := s.rva[r.siteSection] + r.siteOff
				item := uint16(defType)<<12 | uint16(siteRVA&0x0fff)
				binary.LittleEndian.PutUint16(img[entry:], item)
				entry += 2
				targetRVA := s.rva[r.targetSec] + r.targetOff
				stored := s.imageBase + uint64(targetRVA)
				sitePhys := s.raw[r.siteSection] + r.siteOff
				if o.wide {
					binary.LittleEndian.PutUint64(img[sitePhys:], stored)
				} else {
					binary.LittleEndian.PutUint32(img[sitePhys:], uint32(stored))
				}
				s.relocSites = append(s.relocSites, synthSite{
					siteRVA: siteRVA, siteSection: r.siteSection,
					targetSec: r.targetSec, targetOff: r.targetOff,
					targetRVA: targetRVA, entryPhysical: entry - 2,
				})
			}
			if n%2 != 0 {
				binary.LittleEndian.PutUint16(img[entry:], 0) // ABSOLUTE pad
			}
			cursor += blockSize
			dirSize += blockSize
		}
		// Sort recorded sites by physical entry offset for predictable tests.
		s.relocDirLen = dirSize
		dirs[IMAGE_DIRECTORY_ENTRY_BASERELOC] = DataDirectory{
			VirtualAddress: s.relocDirRVA,
			Size:           dirSize,
		}
		writeDirs(img, 0x98, o.wide, dirs)
	}

	if o.mutate != nil {
		o.mutate(img)
	}
	s.image = img
	return s
}

func writeDirs(img []byte, optOff int, wide bool, dirs [16]DataDirectory) {
	size := binary.Size(OptionalHeader32{})
	if wide {
		size = binary.Size(OptionalHeader64{})
	}
	base := optOff + size - 16*8
	var b bytes.Buffer
	_ = binary.Write(&b, binary.LittleEndian, dirs)
	copy(img[base:], b.Bytes())
}
