package regparser

import (
	"fmt"
	"io"
)

type DirtyPage struct {
	Reader     io.ReaderAt
	DataOffset int64
	PageOffset uint32
	PageSize   uint32
}

func (self DirtyPage) Data() ([]byte, error) {
	buf := make([]byte, self.PageSize)

	if n, err := self.Reader.ReadAt(buf, self.DataOffset); err != nil {
		return nil, err
	} else if n != int(self.PageSize) {
		return nil, fmt.Errorf("reader returned unexpected size (got %#x, want %#x)", n, self.PageSize)
	}

	return buf, nil
}

func (self HIVE_LOG_ENTRY) GetDirtyPages() []*DirtyPage {
	x := &HIVE_DIRTY_PAGE_REF{}

	// A corrupted DirtyPagesCount must not be allowed to trigger a
	// huge allocation or read past the end of the log file.
	count := self.DirtyPagesCount()
	if maxN := uint32(maxArrayBytes / x.Size()); count > maxN {
		count = maxN
	}
	if size := readerSize(self.Reader); size >= 0 {
		available := size - (self.Offset +
			self.Profile.Off_HIVE_LOG_ENTRY_DirtyPageRefs)
		if available < 0 {
			return nil
		}
		if maxN := uint32(available / int64(x.Size())); count > maxN {
			count = maxN
		}
	}

	pages := make([]*DirtyPage, 0, count)

	page_data_offset := self.Offset + self.Profile.Off_HIVE_LOG_ENTRY_DirtyPageRefs + int64(count)*int64(x.Size())

	for i := uint32(0); i < count; i++ {
		pageRef := self.Profile.HIVE_DIRTY_PAGE_REF(
			self.Reader,
			self.Profile.Off_HIVE_LOG_ENTRY_DirtyPageRefs+
				self.Offset+int64(i)*int64(x.Size()))

		pageSize := pageRef.PageSize()
		// Reject implausible page sizes from damaged logs.
		if pageSize == 0 || pageSize > maxArrayBytes {
			continue
		}
		page := &DirtyPage{
			Reader:     self.Reader,
			DataOffset: page_data_offset,
			PageOffset: pageRef.PageOffset(),
			PageSize:   pageSize,
		}
		page_data_offset += int64(pageSize)

		pages = append(pages, page)
	}

	return pages
}
