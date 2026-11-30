# oggvorbis
a native go ogg/vorbis decoder

[![GoDoc](https://godocs.io/github.com/jfreymuth/oggvorbis?status.svg)](https://godocs.io/github.com/jfreymuth/oggvorbis)

## Usage

This package provides the type oggvorbis.Reader, which can be used to read .ogg files.

	r, err := oggvorbis.NewReader(reader)
	// handle error

	fmt.Println(r.SampleRate())
	fmt.Println(r.Channels())

	buffer := make([]float32, 8192)
	for {
		n, err := r.Read(buffer)

		// use buffer[:n]

		if err == io.EOF {
			break
		}
		if err != nil {
			// handle error
		}
	}

The reader also provides methods for seeking, these will only work if the reader
was created from an io.ReadSeeker.

There are also convenience functions to read an entire (small) file, similar to ioutil.ReadAll.

	data, format, err := oggvorbis.ReadAll(reader)

## Recovering from damaged pages

`NewReader` is strict: a missing or corrupt page stops decoding. For sources
where that is not acceptable, `NewRecoveringReader` keeps playing through
damage:

	r, err := oggvorbis.NewRecoveringReader(reader, oggvorbis.RecoveryOptions{
		MaxScanBytes: 1 << 20, // forward search budget after a bad page
		MaxGapFrames: 44100,   // never replace more than one second with silence
	})

	// SampleRate, Channels, Bitrate, CommentHeader, Position, Length and Read
	// work exactly as on a Reader created by NewReader.

It uses the same methods as `Reader`; `SetPosition` reports that the stream is
not seekable, and `Length` is only known once the end-of-stream page has been
read. The recovering reader always treats its input as non seekable, even when
the source implements io.Seeker, so it never reads backwards.

What recovery sounds like:

- Damage is repaired only after all three Vorbis headers are read and at least
  one audio page granule has been confirmed. A damaged header is fatal.
- A lost page (the page sequence number jumps forward) or a page with a bad CRC
  is a gap. The reader scans forward for the next page with the same serial
  number, a valid checksum, and a forward page number. `OggS` bytes inside a
  packet body are not treated as a page start.
- Complete packets that survive on either side are decoded normally. A packet
  that was split across the gap is discarded rather than stitched together; the
  orphaned continuation suffix of the recovery page is dropped.
- Once a following page provides a granule, the distance between the last
  confirmed sample and the first recovered sample is filled with exact silence
  and the recovered audio continues. Samples that arrive before a recovery
  anchor is known are buffered, never delivered early.
- On an undamaged file the output is sample-for-sample identical to `NewReader`.
- Gaps larger than `MaxGapFrames`, scans longer than `MaxScanBytes`, unexpected
  serial numbers, rewind/duplicate page numbers, unreadable headers or audio
  packets, and end-of-stream before a recovery anchor are reported as errors
  (all wrapping `ErrRecovery`). Audio is never invented beyond the exact
  silent gap described above.

Memory stays bounded: the reader keeps the headers, the current page and
partial packet, the decoder workspace, and the compressed/PCM data buffered
while waiting for a recovery anchor (at most `MaxScanBytes` compressed bytes and
`MaxGapFrames` plus two maximum-packet outputs of PCM). Undamaged streams are
not limited by `MaxScanBytes` in total length.

## Contributing

Please note that LLM-generated contributions will not be accepted
