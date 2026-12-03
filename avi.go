package riff

// AVIAudioReader is a one-shot reader for an uncompressed (integer) PCM
// audio stream stored in an AVI container.
//
// AVI files interleave the chunks of all of their streams. The reader walks
// the container strictly in file order (it never seeks and never uses the
// optional idx1 index), skipping every chunk that doesn't belong to the
// selected stream. Audio chunks may be stored directly in the `movi` list or
// inside nested `LIST .../rec ` lists; both layouts are handled.
//
// The AVI stream number is derived from the physical order of the `strl`
// lists in `hdrl`, not from the ordinal of the audio stream. For instance, if
// a video stream is declared first and two audio streams follow, selecting
// audio track 0 means selecting stream 01 (chunk ID "01wb").
//
// Reads return contiguous PCM bytes together with the rational time
// (in seconds, as a *big.Rat) of the first frame covered by the read. The
// time base comes from the selected stream's own strh (dwScale/dwRate and
// dwStart).

import (
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"io/ioutil"
	"math/big"
)

var (
	// ErrNoAudioTrackSpecified is returned when no audio track number was
	// provided to the AVI reader constructor.
	ErrNoAudioTrackSpecified = errors.New("riff: no audio track specified")
	// ErrAudioTrackNotFound is returned when the requested audio track
	// doesn't exist in the AVI hdrl.
	ErrAudioTrackNotFound = errors.New("riff: requested PCM audio track not found")
	// ErrUnsupportedAudio is returned when the selected audio stream is not
	// integer PCM with one or two channels.
	ErrUnsupportedAudio = errors.New("riff: unsupported audio stream")
	// ErrInvalidAVIStream is returned when the stream headers are
	// inconsistent (clock ratio, block alignment, sample size, ...).
	ErrInvalidAVIStream = errors.New("riff: inconsistent AVI stream headers")

	// Convenience aliases for callers using different terminology.
	ErrNoTrackSelected     = ErrNoAudioTrackSpecified
	ErrNoAudioTrack        = ErrNoAudioTrackSpecified
	ErrNoTrack             = ErrNoAudioTrackSpecified
	ErrPCMTrackNotFound    = ErrAudioTrackNotFound
	ErrPCMStreamNotFound   = ErrAudioTrackNotFound
	ErrNoPCMStream         = ErrAudioTrackNotFound
	ErrAVIStreamNotPCM     = ErrUnsupportedAudio
	ErrUnsupportedPCM      = ErrUnsupportedAudio
	ErrInvalidStreamHeader = ErrInvalidAVIStream
)

var (
	aviListID = [4]byte{'L', 'I', 'S', 'T'}
	aviHdrlID = [4]byte{'h', 'd', 'r', 'l'}
	aviStrlID = [4]byte{'s', 't', 'r', 'l'}
	aviStrhID = [4]byte{'s', 't', 'r', 'h'}
	aviStrfID = [4]byte{'s', 't', 'r', 'f'}
	aviMoviID = [4]byte{'m', 'o', 'v', 'i'}
	aviAudsID = [4]byte{'a', 'u', 'd', 's'}
	aviWBID   = [4]byte{'w', 'b'}
	aviPCMTag = uint16(1)
	aviExtTag = uint16(0xfffe)
)

// aviStream is the subset of a strl description needed to select and read an
// audio stream.
type aviStream struct {
	number int

	// strh
	hasStrh  bool
	fccType  [4]byte
	scale    uint32
	rate     uint32
	start    uint32
	length   uint32
	sampleSz uint32

	// strf (WAVE format)
	hasStrf    bool
	formatTag  uint16
	channels   uint16
	sampleRate uint32
	avgBytes   uint32
	blockAlign uint16
	bits       uint16
	pcm        bool
}

// aviRegion is one open LIST (or the movi list) during the sequential walk.
// remaining counts payload bytes still to visit; padAfter records the RIFF
// padding byte that follows the LIST at its parent's level.
type aviRegion struct {
	remaining int64
	padAfter  bool
}

// AVIAudioReader streams PCM from one integer PCM AVI audio stream.
type AVIAudioReader struct {
	r io.Reader

	audioTrack int
	streams    []aviStream
	selected   *aviStream

	streamNumber int
	chunkID      [4]byte
	frameSize    int
	channels     int
	bits         uint16
	sampleRate   uint32

	scale uint32
	rate  uint32
	start uint32

	// Sequential state after the movi list header has been consumed.
	moviRemaining int64
	scanStarted   bool
	stack         []aviRegion

	pendingActive    bool
	pendingRemaining int64
	pendingPad       bool

	// audioBytes is the number of PCM bytes handed to the caller. It is used
	// to derive the rational time of the first frame of each read.
	audioBytes int64

	termErr error
}

// AVIReader is an alias kept for callers that don't need "audio" in the name.
type AVIReader = AVIAudioReader

// NewAVIAudioReader creates a one-shot reader for the audio track with the
// given zero-based ordinal. The ordinal is among the AVI audio streams in
// hdrl, in their physical order. If track is omitted (or negative),
// ErrNoAudioTrackSpecified is returned.
//
// Only integer PCM streams with one or two channels are supported.
func NewAVIAudioReader(r io.Reader, track ...int) (*AVIAudioReader, error) {
	if r == nil {
		return nil, errors.New("riff: nil reader")
	}
	if len(track) == 0 {
		return nil, ErrNoAudioTrackSpecified
	}
	if len(track) > 1 {
		return nil, fmt.Errorf("riff: only one audio track can be selected")
	}
	if track[0] < 0 {
		return nil, ErrNoAudioTrackSpecified
	}
	a := &AVIAudioReader{r: r, audioTrack: track[0]}
	if err := a.readContainer(); err != nil {
		return nil, err
	}
	return a, nil
}

// NewAVIReader is an alias for NewAVIAudioReader.
func NewAVIReader(r io.Reader, track ...int) (*AVIAudioReader, error) {
	return NewAVIAudioReader(r, track...)
}

// NewAVITrackReader is an alias for NewAVIAudioReader.
func NewAVITrackReader(r io.Reader, track ...int) (*AVIAudioReader, error) {
	return NewAVIAudioReader(r, track...)
}

// NewAVIAudioTrackReader is an alias for NewAVIAudioReader.
func NewAVIAudioTrackReader(r io.Reader, track ...int) (*AVIAudioReader, error) {
	return NewAVIAudioReader(r, track...)
}

// NewAVI is an alias for NewAVIAudioReader.
func NewAVI(r io.Reader, track ...int) (*AVIAudioReader, error) {
	return NewAVIAudioReader(r, track...)
}

// NewAVIPCMReader is an alias for NewAVIAudioReader.
func NewAVIPCMReader(r io.Reader, track ...int) (*AVIAudioReader, error) {
	return NewAVIAudioReader(r, track...)
}

// NewPCMTrackReader is an alias for NewAVIAudioReader.
func NewPCMTrackReader(r io.Reader, track ...int) (*AVIAudioReader, error) {
	return NewAVIAudioReader(r, track...)
}

// NewTrackReader is an alias for NewAVIAudioReader.
func NewTrackReader(r io.Reader, track ...int) (*AVIAudioReader, error) {
	return NewAVIAudioReader(r, track...)
}

// StreamNumber returns the physical AVI stream number (the index of its strl
// in hdrl). This is the number used in chunk IDs ("01wb", "02wb", ...).
func (a *AVIAudioReader) StreamNumber() int {
	if a == nil || a.selected == nil {
		return -1
	}
	return a.streamNumber
}

// TrackNumber returns the zero-based audio track ordinal that was selected.
func (a *AVIAudioReader) TrackNumber() int {
	if a == nil {
		return -1
	}
	return a.audioTrack
}

// ChunkID returns the fourcc of the selected stream's data chunks.
func (a *AVIAudioReader) ChunkID() [4]byte {
	if a == nil {
		return [4]byte{}
	}
	return a.chunkID
}

// Channels returns the number of channels of the selected stream.
func (a *AVIAudioReader) Channels() int {
	if a == nil {
		return 0
	}
	return a.channels
}

// BitsPerSample returns the bit depth of the selected stream.
func (a *AVIAudioReader) BitsPerSample() int {
	if a == nil {
		return 0
	}
	return int(a.bits)
}

// SampleRate returns the sample rate of the selected stream.
func (a *AVIAudioReader) SampleRate() uint32 {
	if a == nil {
		return 0
	}
	return a.sampleRate
}

// FrameSize returns the size in bytes of one PCM frame (all channels).
func (a *AVIAudioReader) FrameSize() int {
	if a == nil {
		return 0
	}
	return a.frameSize
}

// FirstFrameTime returns the rational time, in seconds, of the first frame of
// the selected stream. It is computed from strh's dwStart, dwScale and dwRate
// only; no media data has to have been read.
func (a *AVIAudioReader) FirstFrameTime() *big.Rat {
	if a == nil || a.selected == nil {
		return nil
	}
	return a.frameTime(0)
}

// FirstTimestamp is an alias for FirstFrameTime.
func (a *AVIAudioReader) FirstTimestamp() *big.Rat { return a.FirstFrameTime() }

// StartTime is an alias for FirstFrameTime.
func (a *AVIAudioReader) StartTime() *big.Rat { return a.FirstFrameTime() }

// CurrentFrameTime returns the rational time of the next frame to be read.
func (a *AVIAudioReader) CurrentFrameTime() *big.Rat {
	if a == nil || a.selected == nil || a.frameSize <= 0 {
		return nil
	}
	return a.frameTime(a.audioBytes / int64(a.frameSize))
}

func (a *AVIAudioReader) frameTime(frame int64) *big.Rat {
	// (dwStart + frame) * dwScale / dwRate
	num := new(big.Int).SetUint64(uint64(a.start))
	if frame > 0 {
		num.Add(num, new(big.Int).SetUint64(uint64(frame)))
	}
	num.Mul(num, new(big.Int).SetUint64(uint64(a.scale)))
	return new(big.Rat).SetFrac(num, new(big.Int).SetUint64(uint64(a.rate)))
}

// Read reads up to len(p) bytes of contiguous PCM from the selected stream.
// Chunks belonging to other streams (video, other audio tracks, index chunks,
// unknown chunks) are skipped transparently, and reads may cross AVI chunk
// boundaries. If any bytes are returned, firstFrameTime is the rational time
// of the first frame covered by those bytes.
//
// Note that this method returns a rational timestamp in addition to the usual
// byte count, so AVIAudioReader intentionally doesn't implement io.Reader.
// Use ReadPCM if a different name is preferred.
func (a *AVIAudioReader) Read(p []byte) (n int, firstFrameTime *big.Rat, err error) {
	if a == nil {
		return 0, nil, errors.New("riff: nil AVIAudioReader")
	}
	if len(p) == 0 {
		return 0, a.CurrentFrameTime(), nil
	}
	if a.termErr != nil {
		return 0, nil, a.termErr
	}

	tsp := a.CurrentFrameTime()
	for n < len(p) {
		if a.pendingActive {
			if a.pendingRemaining > 0 {
				want := len(p) - n
				if int64(want) > a.pendingRemaining {
					want = int(a.pendingRemaining)
				}
				m, rerr := io.ReadFull(a.r, p[n:n+want])
				if m > 0 {
					n += m
					a.pendingRemaining -= int64(m)
					a.audioBytes += int64(m)
				}
				if rerr != nil {
					a.termErr = rerr
					if n > 0 {
						return n, tsp, rerr
					}
					return 0, nil, rerr
				}
				continue
			}
			if err := a.finishPendingChunk(); err != nil {
				a.termErr = err
				if n > 0 {
					return n, tsp, err
				}
				return 0, nil, err
			}
			continue
		}

		found, serr := a.nextAudioChunk()
		if serr != nil {
			a.termErr = serr
			if n > 0 {
				return n, tsp, serr
			}
			return 0, nil, serr
		}
		if !found {
			a.termErr = io.EOF
			if n > 0 {
				return n, tsp, nil
			}
			return 0, nil, io.EOF
		}
	}
	return n, tsp, nil
}

// ReadPCM is an alias for Read.
func (a *AVIAudioReader) ReadPCM(p []byte) (n int, firstFrameTime *big.Rat, err error) {
	return a.Read(p)
}

// ReadFrame reads exactly one PCM frame (FrameSize() bytes). A short frame is
// returned only at the end of the stream or on a malformed/truncated chunk.
func (a *AVIAudioReader) ReadFrame() (frame []byte, firstFrameTime *big.Rat, err error) {
	if a == nil {
		return nil, nil, errors.New("riff: nil AVIAudioReader")
	}
	n, ts, rerr := a.Read(make([]byte, a.frameSize))
	return make([]byte, n), ts, rerr
}

// NextChunk returns the complete payload of the next chunk belonging to the
// selected audio stream, together with the rational time of its first frame.
// Chunks of every other stream are skipped. The method must not be mixed with
// a partially consumed Read call.
func (a *AVIAudioReader) NextChunk() (pcm []byte, firstFrameTime *big.Rat, err error) {
	if a == nil {
		return nil, nil, errors.New("riff: nil AVIAudioReader")
	}
	if a.termErr != nil {
		return nil, nil, a.termErr
	}
	if a.pendingActive {
		return nil, nil, fmt.Errorf("%w: pending Read must be completed first", ErrUnexpectedData)
	}
	ts := a.CurrentFrameTime()
	found, serr := a.nextAudioChunk()
	if serr != nil {
		a.termErr = serr
		return nil, nil, serr
	}
	if !found {
		a.termErr = io.EOF
		return nil, nil, io.EOF
	}

	size := a.pendingRemaining
	if size <= 0 {
		if err := a.finishPendingChunk(); err != nil {
			a.termErr = err
			return nil, nil, err
		}
		return []byte{}, ts, nil
	}
	data := make([]byte, int(size))
	n, rerr := io.ReadFull(a.r, data)
	a.audioBytes += int64(n)
	if rerr != nil {
		if rerr == io.EOF {
			rerr = io.ErrUnexpectedEOF
		}
		a.termErr = rerr
		return data[:n], ts, rerr
	}
	if err := a.finishPendingChunk(); err != nil {
		a.termErr = err
		return data, ts, err
	}
	return data, ts, nil
}

// Next is an alias for NextChunk.
func (a *AVIAudioReader) Next() (pcm []byte, firstFrameTime *big.Rat, err error) {
	return a.NextChunk()
}

func (a *AVIAudioReader) finishPendingChunk() error {
	if a.pendingPad {
		if err := aviSkipBytes(a.r, 1); err != nil {
			a.pendingActive = false
			return err
		}
		a.pendingPad = false
	}
	a.pendingActive = false
	a.pendingRemaining = 0
	return nil
}

// readContainer consumes the RIFF header, hdrl and the movi list header.
// After it returns, the underlying reader is positioned at the first child of
// movi and all metadata needed by Read has been validated.
func (a *AVIAudioReader) readContainer() error {
	var hdr [12]byte
	if _, err := io.ReadFull(a.r, hdr[:]); err != nil {
		return aviEOFError(err)
	}
	if [4]byte{hdr[0], hdr[1], hdr[2], hdr[3]} != RiffID {
		return ErrFmtNotSupported
	}
	format := [4]byte{hdr[8], hdr[9], hdr[10], hdr[11]}
	if format != aviFormatID {
		return ErrFmtNotSupported
	}
	size := int64(binary.LittleEndian.Uint32(hdr[4:8]))
	if size < 4 {
		return fmt.Errorf("%w: RIFF size too small", ErrUnexpectedData)
	}
	remaining := size - 4

	hdrlSeen := false
	for remaining > 0 {
		if remaining < 8 {
			return fmt.Errorf("%w: truncated RIFF chunk header", ErrUnexpectedData)
		}
		id, chunkSize, err := aviReadChunkHeader(a.r)
		if err != nil {
			return err
		}
		remaining -= 8
		if chunkSize > remaining {
			return fmt.Errorf("%w: chunk %q overruns RIFF", ErrUnexpectedData, id)
		}
		pad := chunkSize & 1

		if id == aviListID {
			if chunkSize < 4 {
				return fmt.Errorf("%w: LIST too small", ErrUnexpectedData)
			}
			listType, err := aviReadFourCC(a.r)
			if err != nil {
				return err
			}
			remaining -= 4
			body := chunkSize - 4

			switch listType {
			case aviHdrlID:
				if err := a.parseHdrl(body); err != nil {
					return err
				}
				remaining -= body
				if pad != 0 {
					if err := aviSkipBytes(a.r, 1); err != nil {
						return err
					}
					remaining--
				}
				hdrlSeen = true
				if err := a.selectTrack(); err != nil {
					return err
				}
			case aviMoviID:
				if !hdrlSeen {
					return fmt.Errorf("%w: movi before hdrl", ErrUnexpectedData)
				}
				// Leave the reader at the first child of movi. The movi LIST
				// padding byte belongs after its payload and is not needed here.
				a.moviRemaining = body
				a.scanStarted = false
				return nil
			default:
				if err := aviSkipBytes(a.r, body); err != nil {
					return err
				}
				remaining -= body
				if pad != 0 {
					if err := aviSkipBytes(a.r, 1); err != nil {
						return err
					}
					remaining--
				}
			}
			continue
		}

		// Not a list: skip it whole.
		if err := aviSkipBytes(a.r, chunkSize); err != nil {
			return err
		}
		remaining -= chunkSize
		if pad != 0 {
			if err := aviSkipBytes(a.r, 1); err != nil {
				return err
			}
			remaining--
		}
	}
	return fmt.Errorf("%w: movi list not found", ErrUnexpectedData)
}

func (a *AVIAudioReader) parseHdrl(body int64) error {
	rem := body
	for rem > 0 {
		if rem < 8 {
			return fmt.Errorf("%w: truncated hdrl chunk", ErrUnexpectedData)
		}
		id, size, err := aviReadChunkHeader(a.r)
		if err != nil {
			return err
		}
		rem -= 8
		if size > rem {
			return fmt.Errorf("%w: hdrl chunk %q overruns its parent", ErrUnexpectedData, id)
		}
		pad := size & 1

		if id == aviListID {
			if size < 4 {
				return fmt.Errorf("%w: hdrl LIST too small", ErrUnexpectedData)
			}
			listType, err := aviReadFourCC(a.r)
			if err != nil {
				return err
			}
			rem -= 4
			content := size - 4
			if listType == aviStrlID {
				if err := a.parseStrl(content); err != nil {
					return err
				}
			} else if err := aviSkipBytes(a.r, content); err != nil {
				return err
			}
			rem -= content
			if pad != 0 {
				if err := aviSkipBytes(a.r, 1); err != nil {
					return err
				}
				rem--
			}
			continue
		}

		if err := aviSkipBytes(a.r, size); err != nil {
			return err
		}
		rem -= size
		if pad != 0 {
			if err := aviSkipBytes(a.r, 1); err != nil {
				return err
			}
			rem--
		}
	}
	return nil
}

func (a *AVIAudioReader) parseStrl(body int64) error {
	s := aviStream{number: len(a.streams)}
	rem := body
	for rem > 0 {
		if rem < 8 {
			return fmt.Errorf("%w: truncated strl chunk", ErrUnexpectedData)
		}
		id, size, err := aviReadChunkHeader(a.r)
		if err != nil {
			return err
		}
		rem -= 8
		if size > rem {
			return fmt.Errorf("%w: strl chunk %q overruns its parent", ErrUnexpectedData, id)
		}
		pad := size & 1

		switch id {
		case aviStrhID:
			if err := parseStrh(a.r, &s, size); err != nil {
				return err
			}
		case aviStrfID:
			if err := parseStrf(a.r, &s, size); err != nil {
				return err
			}
		default:
			if err := aviSkipBytes(a.r, size); err != nil {
				return err
			}
		}
		rem -= size
		if pad != 0 {
			if err := aviSkipBytes(a.r, 1); err != nil {
				return err
			}
			rem--
		}
	}
	a.streams = append(a.streams, s)
	return nil
}

func parseStrh(r io.Reader, s *aviStream, size int64) error {
	if size < 48 {
		return fmt.Errorf("%w: strh is too small", ErrUnexpectedData)
	}
	n := size
	if n > 56 {
		n = 56
	}
	buf, err := aviReadBytes(r, n)
	if err != nil {
		return err
	}
	copy(s.fccType[:], buf[0:4])
	s.scale = binary.LittleEndian.Uint32(buf[20:24])
	s.rate = binary.LittleEndian.Uint32(buf[24:28])
	s.start = binary.LittleEndian.Uint32(buf[28:32])
	s.length = binary.LittleEndian.Uint32(buf[32:36])
	s.sampleSz = binary.LittleEndian.Uint32(buf[44:48])
	s.hasStrh = true
	if err := aviSkipBytes(r, size-int64(n)); err != nil {
		return err
	}
	return nil
}

func parseStrf(r io.Reader, s *aviStream, size int64) error {
	if size < 16 {
		return fmt.Errorf("%w: strf is too small", ErrUnexpectedData)
	}
	buf, err := aviReadBytes(r, 16)
	if err != nil {
		return err
	}
	s.formatTag = binary.LittleEndian.Uint16(buf[0:2])
	s.channels = binary.LittleEndian.Uint16(buf[2:4])
	s.sampleRate = binary.LittleEndian.Uint32(buf[4:8])
	s.avgBytes = binary.LittleEndian.Uint32(buf[8:12])
	s.blockAlign = binary.LittleEndian.Uint16(buf[12:14])
	s.bits = binary.LittleEndian.Uint16(buf[14:16])
	s.pcm = s.formatTag == aviPCMTag
	s.hasStrf = true

	left := size - 16
	if s.formatTag == aviExtTag {
		if size < 40 {
			return fmt.Errorf("%w: WAVE_FORMAT_EXTENSIBLE strf is too small", ErrUnexpectedData)
		}
		ext, err := aviReadBytes(r, 24)
		if err != nil {
			return err
		}
		// The first four bytes of the SubFormat GUID hold the format tag.
		s.pcm = binary.LittleEndian.Uint32(ext[8:12]) == uint32(aviPCMTag)
		left -= 24
	}
	return aviSkipBytes(r, left)
}

func (a *AVIAudioReader) selectTrack() error {
	if a.selected != nil {
		return nil
	}
	audioIndex := 0
	for i := range a.streams {
		s := &a.streams[i]
		if !s.hasStrh || s.fccType != aviAudsID {
			continue
		}
		if audioIndex == a.audioTrack {
			if !s.hasStrf {
				return fmt.Errorf("%w: audio stream has no strf", ErrInvalidAVIStream)
			}
			return a.configure(s)
		}
		audioIndex++
	}
	return ErrAudioTrackNotFound
}

func (a *AVIAudioReader) configure(s *aviStream) error {
	if !s.pcm {
		return ErrUnsupportedAudio
	}
	if s.channels < 1 || s.channels > 2 {
		return fmt.Errorf("%w: %d channels", ErrUnsupportedAudio, s.channels)
	}
	if s.bits == 0 || s.bits > 32 || s.bits%8 != 0 {
		return fmt.Errorf("%w: %d bits per sample", ErrUnsupportedAudio, s.bits)
	}
	if s.sampleRate == 0 {
		return fmt.Errorf("%w: zero sample rate", ErrInvalidAVIStream)
	}

	frameSize := int(s.channels) * int(s.bits) / 8
	if frameSize <= 0 {
		return fmt.Errorf("%w: invalid frame size", ErrInvalidAVIStream)
	}
	if int(s.blockAlign) != frameSize {
		return fmt.Errorf("%w: strf block align %d != frame size %d", ErrInvalidAVIStream, s.blockAlign, frameSize)
	}
	if s.sampleSz != 0 && int(s.sampleSz) != frameSize {
		return fmt.Errorf("%w: strh sample size %d != frame size %d", ErrInvalidAVIStream, s.sampleSz, frameSize)
	}
	if s.scale == 0 || s.rate == 0 {
		return fmt.Errorf("%w: zero strh clock ratio", ErrInvalidAVIStream)
	}
	clock := new(big.Rat).SetFrac(
		new(big.Int).SetUint64(uint64(s.rate)),
		new(big.Int).SetUint64(uint64(s.scale)),
	)
	want := new(big.Rat).SetInt64(int64(s.sampleRate))
	if clock.Cmp(want) != 0 {
		return fmt.Errorf("%w: strh clock %d/%d != sample rate %d", ErrInvalidAVIStream, s.rate, s.scale, s.sampleRate)
	}
	if s.number < 0 || s.number > 99 {
		return fmt.Errorf("%w: unsupported stream number %d", ErrInvalidAVIStream, s.number)
	}

	a.selected = s
	a.streamNumber = s.number
	a.chunkID = [4]byte{byte('0' + s.number/10), byte('0' + s.number%10), aviWBID[0], aviWBID[1]}
	a.frameSize = frameSize
	a.channels = int(s.channels)
	a.bits = s.bits
	a.sampleRate = s.sampleRate
	a.scale = s.scale
	a.rate = s.rate
	a.start = s.start
	return nil
}

// nextAudioChunk walks the nested movi structure in file order until it finds
// a chunk for the selected stream. It only consumes bytes belonging to other
// chunks; selected chunk payload is left for the caller.
func (a *AVIAudioReader) nextAudioChunk() (bool, error) {
	if !a.scanStarted {
		a.stack = append(a.stack[:0], aviRegion{remaining: a.moviRemaining})
		a.scanStarted = true
	}
	for len(a.stack) > 0 {
		top := &a.stack[len(a.stack)-1]
		if top.remaining == 0 {
			if top.padAfter {
				if err := aviSkipBytes(a.r, 1); err != nil {
					return false, err
				}
				top.padAfter = false
			}
			a.stack = a.stack[:len(a.stack)-1]
			continue
		}
		if top.remaining < 8 {
			return false, fmt.Errorf("%w: truncated movi chunk header", ErrUnexpectedData)
		}
		id, size, err := aviReadChunkHeader(a.r)
		if err != nil {
			return false, err
		}
		pad := size & 1
		total := int64(8) + size + pad
		if total > top.remaining {
			return false, fmt.Errorf("%w: chunk %q overruns its parent list", ErrUnexpectedData, id)
		}
		top.remaining -= total

		if id == aviListID {
			if size < 4 {
				return false, fmt.Errorf("%w: movi LIST too small", ErrUnexpectedData)
			}
			if _, err := aviReadFourCC(a.r); err != nil {
				return false, err
			}
			a.stack = append(a.stack, aviRegion{remaining: size - 4, padAfter: pad != 0})
			continue
		}
		if id == a.chunkID {
			a.pendingActive = true
			a.pendingRemaining = size
			a.pendingPad = pad != 0
			return true, nil
		}
		if err := aviSkipBytes(a.r, size); err != nil {
			return false, err
		}
		if pad != 0 {
			if err := aviSkipBytes(a.r, 1); err != nil {
				return false, err
			}
		}
	}
	return false, nil
}

func aviReadChunkHeader(r io.Reader) ([4]byte, int64, error) {
	var b [8]byte
	if _, err := io.ReadFull(r, b[:]); err != nil {
		return [4]byte{}, 0, aviEOFError(err)
	}
	id := [4]byte{b[0], b[1], b[2], b[3]}
	return id, int64(binary.LittleEndian.Uint32(b[4:8])), nil
}

func aviReadFourCC(r io.Reader) ([4]byte, error) {
	var b [4]byte
	if _, err := io.ReadFull(r, b[:]); err != nil {
		return b, aviEOFError(err)
	}
	return b, nil
}

func aviReadBytes(r io.Reader, n int64) ([]byte, error) {
	buf := make([]byte, int(n))
	if _, err := io.ReadFull(r, buf); err != nil {
		return nil, aviEOFError(err)
	}
	return buf, nil
}

func aviSkipBytes(r io.Reader, n int64) error {
	if n <= 0 {
		return nil
	}
	if _, err := io.CopyN(ioutil.Discard, r, n); err != nil {
		return aviEOFError(err)
	}
	return nil
}

func aviEOFError(err error) error {
	if err == io.EOF || err == io.ErrUnexpectedEOF {
		return io.ErrUnexpectedEOF
	}
	return err
}
