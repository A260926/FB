// Copyright 2013 Richard Lehane. All rights reserved.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

package mscfb

import (
	"encoding/binary"
	"io"
	"os"
	"time"
	"unicode"
	"unicode/utf16"

	"github.com/richardlehane/msoleps/types"
)

// objectType types
const (
	unknown     uint8 = 0x0 // this means unallocated - typically zeroed dir entries
	storage     uint8 = 0x1 // this means dir
	stream      uint8 = 0x2 // this means file
	rootStorage uint8 = 0x5 // this means root
)

type directoryEntryFields struct {
	rawName           [32]uint16     //64 bytes, unicode string encoded in UTF-16. If root, "Root Entry\0" w
	nameLength        uint16         //2 bytes
	objectType        uint8          //1 byte Must be one of the types specified above
	color             uint8          //1 byte Must be 0x00 RED or 0x01 BLACK
	leftSibID         uint32         //4 bytes, Dir? Stream ID of left sibling, if none set to NOSTREAM
	rightSibID        uint32         //4 bytes, Dir? Stream ID of right sibling, if none set to NOSTREAM
	childID           uint32         //4 bytes, Dir? Stream ID of child object, if none set to NOSTREAM
	clsid             types.Guid     // Contains an object class GUID (must be set to zeroes for stream object)
	stateBits         [4]byte        // user-defined flags for storage object
	create            types.FileTime // Windows FILETIME structure
	modify            types.FileTime // Windows FILETIME structure
	startingSectorLoc uint32         // if a stream object, first sector location. If root, first sector of ministream
	streamSize        [8]byte        // if a stream, size of user-defined data. If root, size of ministream
}

func makeDirEntry(b []byte) *directoryEntryFields {
	d := &directoryEntryFields{}
	for i := range d.rawName {
		d.rawName[i] = binary.LittleEndian.Uint16(b[i*2 : i*2+2])
	}
	d.nameLength = binary.LittleEndian.Uint16(b[64:66])
	d.objectType = uint8(b[66])
	d.color = uint8(b[67])
	d.leftSibID = binary.LittleEndian.Uint32(b[68:72])
	d.rightSibID = binary.LittleEndian.Uint32(b[72:76])
	d.childID = binary.LittleEndian.Uint32(b[76:80])
	d.clsid = types.MustGuid(b[80:96])
	copy(d.stateBits[:], b[96:100])
	d.create = types.MustFileTime(b[100:108])
	d.modify = types.MustFileTime(b[108:116])
	d.startingSectorLoc = binary.LittleEndian.Uint32(b[116:120])
	copy(d.streamSize[:], b[120:128])
	return d
}

func appendDirectoryEntries(buf []byte, num int, r *Reader, de *[]*File) {
	for i := 0; i < num; i++ {
		f := &File{r: r}
		f.directoryEntryFields = makeDirEntry(buf[i*128:])
		fixFile(r.header.majorVersion, f)
		f.curSector = f.startingSectorLoc
		*de = append(*de, f)
	}
}

func (r *Reader) setDirEntries() error {
	c := 20
	if r.header.majorVersion > 3 && r.header.numDirectorySectors > 0 {
		if r.header.numDirectorySectors > sliceLimit {
			c = int(sliceLimit)
		} else {
			c = int(r.header.numDirectorySectors)
		}
	}
	de := make([]*File, 0, c)
	num := int(r.sectorSize / 128)
	ss := int(r.sectorSize)
	// Resolve the directory chain through the cached FAT. A loop or bad link
	// in the directory structure is fatal at open time.
	dirLocs, err := r.resolveChain(r.header.directorySectorLoc, r.fat)
	if err != nil {
		return Error{ErrRead, "directory entries chain invalid (" + err.Error() + ")", int64(r.header.directorySectorLoc)}
	}
	// Read the directory sectors, coalescing runs of physically adjacent
	// sectors into a single underlying request.
	for i := 0; i < len(dirLocs); {
		loc := dirLocs[i]
		j := i + 1
		for j < len(dirLocs) && dirLocs[j] == dirLocs[j-1]+1 {
			j++
		}
		runLen := j - i
		if runLen == 1 {
			buf, err := r.readAt(fileOffset(r.sectorSize, loc), ss)
			if err != nil {
				return Error{ErrRead, "directory entries read error (" + err.Error() + ")", fileOffset(r.sectorSize, loc)}
			}
			appendDirectoryEntries(buf, num, r, &de)
		} else {
			buf := make([]byte, ss*runLen)
			if _, err := r.ra.ReadAt(buf, fileOffset(r.sectorSize, loc)); err != nil {
				return Error{ErrRead, "directory entries read error (" + err.Error() + ")", fileOffset(r.sectorSize, loc)}
			}
			for t := 0; t < runLen; t++ {
				appendDirectoryEntries(buf[t*ss:(t+1)*ss], num, r, &de)
			}
		}
		i = j
	}
	if len(de) == 0 {
		return Error{ErrFormat, "no directory entries found", 0}
	}
	r.direntries = de
	return nil
}

func fixFile(v uint16, f *File) {
	fixName(f)
	if f.objectType != stream {
		return
	}
	// if the MSCFB major version is 4, then this can be a uint64 otherwise is a uint32 and the least signficant bits can contain junk
	if v > 3 {
		f.Size = int64(binary.LittleEndian.Uint64(f.streamSize[:]))
	} else {
		f.Size = int64(binary.LittleEndian.Uint32(f.streamSize[:4]))
	}
	// no negative file sizes
	if f.Size < 0 {
		f.Size = 0
	}
}

func fixName(f *File) {
	// From the spec:
	// "The length [name] MUST be a multiple of 2, and include the terminating null character in the count.
	// This length MUST NOT exceed 64, the maximum size of the Directory Entry Name field."
	if f.nameLength < 4 || f.nameLength > 64 {
		return
	}
	nlen := int(f.nameLength/2 - 1)
	f.Initial = f.rawName[0]
	var slen int
	if !unicode.IsPrint(rune(f.Initial)) {
		slen = 1
	}
	f.Name = string(utf16.Decode(f.rawName[slen:nlen]))
}

func (r *Reader) traverse() error {
	r.File = make([]*File, 0, len(r.direntries))
	var (
		recurse func(int, []string)
		err     error
		counter int
	)
	recurse = func(i int, path []string) {
		// prevent cycles, number of recurse calls can't exceed number of directory entries
		counter++
		if counter > len(r.direntries) {
			err = Error{ErrTraverse, "traversal counter overflow", int64(i)}
			return
		}
		if i < 0 || i >= len(r.direntries) {
			err = Error{ErrTraverse, "illegal traversal index", int64(i)}
			return
		}
		file := r.direntries[i]
		if file.leftSibID != noStream {
			recurse(int(file.leftSibID), path)
		}
		r.File = append(r.File, file)
		file.Path = path
		if file.childID != noStream {
			if i > 0 {
				// prevent unbounded allocations from malicious files #20
				if len(path) >= PathLimit {
					err = Error{ErrPathLimit, "maximum recursion depth exceeded. Increase PathLimit if needed.", int64(len(path))}
					return
				}
				// allow sharing of paths between siblings with same parents,
				// otherwise paths need to have their own backing array #17
				newPath := make([]string, len(path)+1)
				copy(newPath, path)
				newPath[len(newPath)-1] = file.Name
				recurse(int(file.childID), newPath)
			} else {
				recurse(int(file.childID), path)
			}
		}
		if file.rightSibID != noStream {
			recurse(int(file.rightSibID), path)
		}
	}
	recurse(0, []string{})
	return err
}

// File represents a MSCFB directory entry
type File struct {
	Name      string   // stream or directory name
	Initial   uint16   // the first character in the name (identifies special streams such as MSOLEPS property sets)
	Path      []string // file path
	Size      int64    // size of stream
	i         int64    // bytes read
	curSector uint32   // next sector for Read | Write (retained for internal compatibility)
	rem       int64    // offset in current sector remaining previous Read | Write (retained for internal compatibility)
	*directoryEntryFields
	r *Reader

	// Resolved sector chain for this stream, built once from the cached FAT
	// or miniFAT. chainErr describes the first structural defect (cycle, free
	// link, out-of-range sector); chain is the genuine prefix reachable before
	// it.
	chainReady bool
	chainMini  bool
	chain      []uint32
	chainErr   error
}

type fileInfo struct{ *File }

func (fi fileInfo) Name() string { return fi.File.Name }
func (fi fileInfo) Size() int64 {
	if fi.objectType != stream {
		return 0
	}
	return fi.File.Size
}
func (fi fileInfo) IsDir() bool        { return fi.mode().IsDir() }
func (fi fileInfo) ModTime() time.Time { return fi.Modified() }
func (fi fileInfo) Mode() os.FileMode  { return fi.File.mode() }
func (fi fileInfo) Sys() interface{}   { return nil }

func (f *File) mode() os.FileMode {
	if f.objectType != stream {
		return os.ModeDir | 0777
	}
	return 0666
}

// FileInfo for this directory entry. Useful for IsDir() (whether a directory entry is a stream (file) or a storage object (dir))
func (f *File) FileInfo() os.FileInfo {
	return fileInfo{f}
}

// ID returns this directory entry's CLSID field
func (f *File) ID() string {
	return f.clsid.String()
}

// Created returns this directory entry's created field
func (f *File) Created() time.Time {
	return f.create.Time()
}

// Created returns this directory entry's modified field
func (f *File) Modified() time.Time {
	return f.modify.Time()
}

// resolveChain builds (once) the ordered sector list for this stream from the
// cached FAT or miniFAT and validates the links. The returned chain is the
// genuine content prefix; chainErr is a mscfb.Error when the chain is broken
// (a loop, a link to a free sector, or an out-of-range sector).
func (f *File) resolveChain() ([]uint32, bool, error) {
	if f.chainReady {
		return f.chain, f.chainMini, f.chainErr
	}
	f.chainReady = true
	f.chainMini = f.Size < miniStreamCutoffSize
	table := f.r.fat
	if f.chainMini {
		table = f.r.miniFat
	}
	f.chain, f.chainErr = f.r.resolveChain(f.startingSectorLoc, table)
	return f.chain, f.chainMini, f.chainErr
}

// mapSector translates a chain sector number to its physical file offset.
// Mini sectors are 64 bytes and live inside the regular sectors of the
// ministream; regular sectors start at file offset (sectorNumber+1)*sectorSize.
func (f *File) mapSector(sid uint32, mini bool) (int64, error) {
	ss := int64(f.r.sectorSize)
	if mini {
		num := f.r.sectorSize / miniStreamSectorSize // mini sectors per regular sector
		sec := int(sid / num)
		if sec < 0 || sec >= len(f.r.header.miniStreamLocs) {
			return 0, Error{ErrRead, "minisector number is outside minisector range", int64(sec)}
		}
		dif := sid % num
		return int64(f.r.header.miniStreamLocs[sec]+1)*ss + int64(dif)*int64(miniStreamSectorSize), nil
	}
	return fileOffset(f.r.sectorSize, sid), nil
}

// segments returns the physical [offset,length) ranges covering the logical
// byte interval [off, off+length) of the stream. Ranges that are physically
// adjacent are merged. If the resolved chain ends before the interval is
// covered (because it is broken), the ranges for the genuine prefix are
// returned together with the chain error.
func (f *File) segments(off, length int64) ([][2]int64, error) {
	chain, mini, chainErr := f.resolveChain()
	if length <= 0 {
		return nil, nil
	}
	var unit int64 = int64(f.r.sectorSize)
	if mini {
		unit = int64(miniStreamSectorSize)
	}
	startK := off / unit
	endK := (off + length - 1) / unit
	segs := make([][2]int64, 0, endK-startK+1)
	var planErr error
	for k := startK; k <= endK; k++ {
		if int(k) >= len(chain) {
			if chainErr != nil {
				planErr = chainErr
			} else {
				planErr = Error{ErrRead, "stream chain is shorter than its declared size", k}
			}
			break
		}
		base, err := f.mapSector(chain[k], mini)
		if err != nil {
			planErr = err
			break
		}
		a := off
		if k*unit > a {
			a = k * unit
		}
		b := off + length
		if (k+1)*unit < b {
			b = (k + 1) * unit
		}
		segs = append(segs, [2]int64{base + (a - k*unit), b - a})
	}
	return compressChain(segs), planErr
}

// Read this directory entry
// Returns 0, io.EOF if no stream is available (i.e. for a storage object)
func (f *File) Read(b []byte) (int, error) {
	if f.Size < 1 || f.i >= f.Size {
		return 0, io.EOF
	}
	sz := len(b)
	if int64(sz) > f.Size-f.i {
		sz = int(f.Size - f.i)
	}
	// get physical ranges for the requested interval from the resolved chain
	str, planErr := f.segments(f.i, int64(sz))
	// now read
	var idx, i int
	for _, v := range str {
		jdx := idx + int(v[1])
		if jdx < idx || jdx > sz {
			return 0, Error{ErrRead, "bad read length", int64(jdx)}
		}
		j, err := f.r.ra.ReadAt(b[idx:jdx], v[0])
		i = i + j
		if err != nil {
			f.i += int64(i)
			return i, Error{ErrRead, "underlying reader fail (" + err.Error() + ")", int64(idx)}
		}
		idx = jdx
	}
	f.i += int64(i)
	// A broken chain is reported once the genuine prefix backing this read has
	// been delivered. Bytes already returned (this call and earlier calls)
	// are all real content of the stream.
	if planErr != nil {
		return i, planErr
	}
	if i != sz {
		err := Error{ErrRead, "bytes read do not match expected read size", int64(i)}
		return i, err
	}
	if f.chainErr != nil && f.i >= f.Size {
		return i, f.chainErr
	}
	if i < len(b) {
		return i, io.EOF
	}
	return i, nil
}

// Write to this directory entry
// Depends on the io.ReaderAt supplied to mscfb.New() being a WriterAt too
// Returns 0, io.EOF if no stream is available (i.e. for a storage object)
func (f *File) Write(b []byte) (int, error) {
	if f.Size < 1 || f.i >= f.Size {
		return 0, io.EOF
	}
	if f.r.wa == nil {
		wa, ok := f.r.ra.(io.WriterAt)
		if !ok {
			return 0, Error{ErrWrite, "mscfb.New must be given ReaderAt convertible to a io.WriterAt in order to write", 0}
		}
		f.r.wa = wa
	}
	sz := len(b)
	if int64(sz) > f.Size-f.i {
		sz = int(f.Size - f.i)
	}
	// get physical ranges for the write from the resolved chain
	str, planErr := f.segments(f.i, int64(sz))
	var idx, i int
	for _, v := range str {
		jdx := idx + int(v[1])
		if jdx < idx || jdx > sz {
			return 0, Error{ErrWrite, "bad write length", int64(jdx)}
		}
		j, err := f.r.wa.WriteAt(b[idx:jdx], v[0])
		i = i + j
		if err != nil {
			f.i += int64(i)
			return i, Error{ErrWrite, "underlying writer fail (" + err.Error() + ")", int64(idx)}
		}
		idx = jdx
	}
	f.i += int64(i)
	if planErr != nil {
		return i, planErr
	}
	if i != sz {
		err := Error{ErrWrite, "bytes written do not match expected write size", int64(i)}
		return i, err
	} else if i < len(b) {
		return i, io.EOF
	}
	return i, nil
}

// ReadAt reads p bytes at offset off from start of file. Does not affect seek place for other reads/writes.
func (f *File) ReadAt(p []byte, off int64) (n int, err error) {
	// memorize place
	mi := f.i
	_, err = f.Seek(off, 0)
	if err == nil {
		n, err = f.Read(p)
	}
	f.i = mi
	return n, err
}

// WriteAt reads p bytes at offset off from start of file. Does not affect seek place for other reads/writes.
func (f *File) WriteAt(p []byte, off int64) (n int, err error) {
	// memorize place
	mi := f.i
	_, err = f.Seek(off, 0)
	if err == nil {
		n, err = f.Write(p)
	}
	f.i = mi
	return n, err
}

// Seek sets the offset for the next Read or Write to offset, interpreted according to whence: 0 means relative to the
// start of the file, 1 means relative to the current offset, and 2 means relative to the end. Seek returns the new
// offset relative to the start of the file and an error, if any.
func (f *File) Seek(offset int64, whence int) (int64, error) {
	var abs int64
	switch whence {
	default:
		return 0, Error{ErrSeek, "invalid whence", int64(whence)}
	case 0:
		abs = offset
	case 1:
		abs = f.i + offset
	case 2:
		abs = f.Size - offset
	}
	switch {
	case abs < 0:
		return f.i, Error{ErrSeek, "can't seek before start of File", abs}
	case abs >= f.Size:
		return f.i, Error{ErrSeek, "can't seek past File length", abs}
	}
	f.i = abs
	return abs, nil
}

func compressChain(locs [][2]int64) [][2]int64 {
	l := len(locs)
	for i, x := 0, 0; i < l && x+1 < len(locs); i++ {
		if locs[x][0]+locs[x][1] == locs[x+1][0] {
			locs[x][1] = locs[x][1] + locs[x+1][1]
			for j := range locs[x+1 : len(locs)-1] {
				locs[x+1+j] = locs[j+x+2]
			}
			locs = locs[:len(locs)-1]
		} else {
			x += 1
		}
	}
	return locs
}
