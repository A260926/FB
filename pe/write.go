package pe

import (
	"bytes"
	"encoding/binary"
	"errors"
	"os"
	"sort"
)

func (peFile *File) Bytes() ([]byte, error) {
	var bytesWritten uint64
	peBuf := bytes.NewBuffer(nil)

	planned := peFile.layoutState != nil
	coffRelocData, coffRelocStart, err := peFile.prepareRelocationLayout()
	if err != nil {
		return nil, err
	}
	// write DOS header and stub
	binary.Write(peBuf, binary.LittleEndian, peFile.DosHeader)
	bytesWritten += uint64(binary.Size(peFile.DosHeader))
	if peFile.DosExists {
		binary.Write(peBuf, binary.LittleEndian, peFile.DosStub)
		bytesWritten += uint64(binary.Size(peFile.DosStub))
	}

	// write Rich header
	if peFile.RichHeader != nil {
		binary.Write(peBuf, binary.LittleEndian, peFile.RichHeader)
		bytesWritten += uint64(len(peFile.RichHeader))
	}

	// main PE header at its declared offset
	peHeaderOffset := int64(peFile.DosHeader.AddressOfNewExeHeader)
	if peFile.layoutState != nil {
		peHeaderOffset = peFile.layoutState.peHeaderOffset
	}

	// apply padding before PE header if necessary. Layout variants keep their
	// planned e_lfanew; legacy files always rewrite the header at e_lfanew, so
	// only a variant can hit the negative-padding case.
	if int64(bytesWritten) != peHeaderOffset {
		if int64(bytesWritten) > peHeaderOffset {
			if !planned {
				return nil, errors.New("pe: DOS header/stub exceeds e_lfanew")
			}
			return nil, errors.New("pe: layout header padding negative")
		}
		padding := make([]byte, peHeaderOffset-int64(bytesWritten))
		binary.Write(peBuf, binary.LittleEndian, padding)
		bytesWritten += uint64(len(padding))
	}

	// write PE header
	peMagic := []byte{'P', 'E', 0x00, 0x00}
	binary.Write(peBuf, binary.LittleEndian, peMagic)
	binary.Write(peBuf, binary.LittleEndian, peFile.FileHeader)
	bytesWritten += uint64(binary.Size(peFile.FileHeader) + len(peMagic))

	var (
		is32bit                              bool
		oldCertTableOffset, oldCertTableSize uint32
	)

	switch peFile.FileHeader.Machine {
	case IMAGE_FILE_MACHINE_I386:
		is32bit = true
		optionalHeader := peFile.OptionalHeader.(*OptionalHeader32)
		binary.Write(peBuf, binary.LittleEndian, peFile.OptionalHeader.(*OptionalHeader32))
		bytesWritten += uint64(binary.Size(optionalHeader))

		oldCertTableOffset = optionalHeader.DataDirectory[CERTIFICATE_TABLE].VirtualAddress
		oldCertTableSize = optionalHeader.DataDirectory[CERTIFICATE_TABLE].Size
	case IMAGE_FILE_MACHINE_AMD64:
		is32bit = false
		optionalHeader := peFile.OptionalHeader.(*OptionalHeader64)
		binary.Write(peBuf, binary.LittleEndian, optionalHeader)
		bytesWritten += uint64(binary.Size(optionalHeader))

		oldCertTableOffset = optionalHeader.DataDirectory[CERTIFICATE_TABLE].VirtualAddress
		oldCertTableSize = optionalHeader.DataDirectory[CERTIFICATE_TABLE].Size
	default:
		return nil, errors.New("architecture not supported")
	}

	// write section headers
	sectionHeaders := make([]SectionHeader32, len(peFile.Sections))
	for idx, section := range peFile.Sections {
		// write section header
		sectionHeader := SectionHeader32{
			Name:                 section.OriginalName,
			VirtualSize:          section.VirtualSize,
			VirtualAddress:       section.VirtualAddress,
			SizeOfRawData:        section.Size,
			PointerToRawData:     section.Offset,
			PointerToRelocations: section.PointerToRelocations,
			PointerToLineNumbers: section.PointerToLineNumbers,
			NumberOfRelocations:  section.NumberOfRelocations,
			NumberOfLineNumbers:  section.NumberOfLineNumbers,
			Characteristics:      section.Characteristics,
		}

		// if the PE file was pulled from memory, the symbol table offset in the header will be wrong.
		// Fix it up by picking the section that lines up, and use the raw offset instead.
		if peFile.FileHeader.PointerToSymbolTable == sectionHeader.VirtualAddress {
			peFile.FileHeader.PointerToSymbolTable = sectionHeader.PointerToRawData
		}

		sectionHeaders[idx] = sectionHeader

		//log.Printf("section: %+v\nsectionHeader: %+v\n", section, sectionHeader)

		binary.Write(peBuf, binary.LittleEndian, sectionHeader)
		bytesWritten += uint64(binary.Size(sectionHeader))
	}

	// write sections' data
	// A layout variant carries independent physical offsets, so its sections
	// are emitted in ascending raw-offset order regardless of section-header
	// order. Legacy files keep their existing section-order emission.
	sectionOrder := make([]int, len(sectionHeaders))
	for i := range sectionOrder {
		sectionOrder[i] = i
	}
	if planned {
		sort.SliceStable(sectionOrder, func(a, b int) bool {
			return sectionHeaders[sectionOrder[a]].PointerToRawData < sectionHeaders[sectionOrder[b]].PointerToRawData
		})
	}
	for _, idx := range sectionOrder {
		sectionHeader := sectionHeaders[idx]
		section := peFile.Sections[idx]
		sectionData, err := section.Data()
		if err != nil {
			return nil, err
		}
		if sectionData == nil { // for sections that weren't in the original file
			sectionData = []byte{}
		}
		if section.Offset != 0 && bytesWritten < uint64(section.Offset) {
			pad := make([]byte, uint64(section.Offset)-bytesWritten)
			peBuf.Write(pad)
			//log.Printf("Padding before section %s at %x: length:%x to:%x\n", section.Name, bytesWritten, len(pad), section.Offset)
			bytesWritten += uint64(len(pad))
		}
		// if our shellcode insertion address is inside this section, insert it at the correct offset in sectionData
		if !planned && peFile.InsertionAddr >= section.Offset && int64(peFile.InsertionAddr) < (int64(section.Offset)+int64(section.Size)-int64(len(peFile.InsertionBytes))) {
			sectionData = append(sectionData, peFile.InsertionBytes[:]...)
			datalen := len(sectionData)
			if sectionHeader.SizeOfRawData > uint32(datalen) {
				paddingSize := sectionHeader.SizeOfRawData - uint32(datalen)
				padding := make([]byte, paddingSize, paddingSize)
				sectionData = append(sectionData, padding...)
				//log.Printf("Padding after section %s: length:%d\n", section.Name, paddingSize)
			}
		}

		binary.Write(peBuf, binary.LittleEndian, sectionData)
		bytesWritten += uint64(len(sectionData))
		if planned && sectionHeader.SizeOfRawData > uint32(len(sectionData)) {
			// Layout variants keep original raw sizes; pad with zeros.
			pad := make([]byte, sectionHeader.SizeOfRawData-uint32(len(sectionData)))
			peBuf.Write(pad)
			bytesWritten += uint64(len(pad))
		}
	}

	if planned {
		// The planned variant already placed every section and its relocation
		// table. Emit any COFF relocation bytes without re-laying-out, then
		// stop: supported variants have no symbols, string table, certificate,
		// or overlay to append.
		if len(coffRelocData) > 0 {
			if bytesWritten < uint64(coffRelocStart) {
				pad := make([]byte, uint64(coffRelocStart)-bytesWritten)
				peBuf.Write(pad)
				bytesWritten += uint64(len(pad))
			}
			peBuf.Write(coffRelocData)
			bytesWritten += uint64(len(coffRelocData))
		}
		peData := peBuf.Bytes()
		peData = peFile.layoutState.applyFault(peData)
		return peData, nil
	}

	if len(coffRelocData) > 0 {
		if bytesWritten < uint64(coffRelocStart) {
			pad := make([]byte, uint64(coffRelocStart)-bytesWritten)
			peBuf.Write(pad)
			bytesWritten += uint64(len(pad))
		}
		peBuf.Write(coffRelocData)
		bytesWritten += uint64(len(coffRelocData))
	}

	if peFile.FileHeader.PointerToSymbolTable > 0 && bytesWritten < uint64(peFile.FileHeader.PointerToSymbolTable) {
		pad := make([]byte, uint64(peFile.FileHeader.PointerToSymbolTable)-bytesWritten)
		peBuf.Write(pad)
		bytesWritten += uint64(len(pad))
	}

	// write symbols
	binary.Write(peBuf, binary.LittleEndian, peFile.COFFSymbols)
	bytesWritten += uint64(binary.Size(peFile.COFFSymbols))

	// write the string table
	binary.Write(peBuf, binary.LittleEndian, peFile.StringTable)
	bytesWritten += uint64(binary.Size(peFile.StringTable))

	var newCertTableOffset, newCertTableSize uint32

	// write the certificate table
	if peFile.CertificateTable != nil {
		newCertTableOffset = uint32(bytesWritten)
		newCertTableSize = uint32(len(peFile.CertificateTable))
	} else {
		newCertTableOffset = 0
		newCertTableSize = 0
	}

	binary.Write(peBuf, binary.LittleEndian, peFile.CertificateTable)
	bytesWritten += uint64(len(peFile.CertificateTable))

	peData := peBuf.Bytes()

	// A layout variant may carry one deliberately corrupted reference field.
	// Apply it only to this call's output; the variant state is unchanged, so
	// repeated serializations remain byte-identical.
	if planned {
		peData = peFile.layoutState.applyFault(peData)
	}

	// write the offset and size of the new Certificate Table if it changed
	if newCertTableOffset != oldCertTableOffset || newCertTableSize != oldCertTableSize {
		certTableInfo := &DataDirectory{
			VirtualAddress: newCertTableOffset,
			Size:           newCertTableSize,
		}

		var certTableInfoBuf bytes.Buffer
		binary.Write(&certTableInfoBuf, binary.LittleEndian, certTableInfo)

		var certTableLoc int64
		if is32bit {
			certTableLoc = int64(peFile.DosHeader.AddressOfNewExeHeader) + 24 + 128
		} else {
			certTableLoc = int64(peFile.DosHeader.AddressOfNewExeHeader) + 24 + 144
		}

		peData = append(peData[:certTableLoc], append(certTableInfoBuf.Bytes(), peData[int(certTableLoc)+binary.Size(certTableInfo):]...)...)
	}

	return peData, nil
}

func (peFile *File) WriteFile(destFile string) error {
	f, err := os.Create(destFile)
	if err != nil {
		return err
	}
	defer f.Close()

	peData, err := peFile.Bytes()
	if err != nil {
		return err
	}

	_, err = f.Write(peData)
	if err != nil {
		return err
	}

	return nil
}
