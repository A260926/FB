// SPDX-FileCopyrightText: 2026 The Pion community <https://pion.ly>
// SPDX-License-Identifier: MIT

package opus

import (
	"fmt"

	"github.com/pion/opus/internal/silk"
)

// DecodeFEC recovers the 20 ms window immediately preceding in the stream
// from a carrier packet that carries SILK in-band low-bitrate redundancy
// (LBRR, RFC 6716 Sections 4.2.4 and 4.2.5). The caller first replays the
// preceding packets with DecodeToInt16 (or another normal decode entry),
// calls DecodeFEC once with the next received carrier, and then hands the same
// carrier to DecodeToInt16 for normal playback.
//
// Supported scope (the initial FEC contract):
//
//   - exactly 20 ms of audio per call (samples returned is sampleRate/50,
//     counted per output channel);
//   - a single Opus frame with frame code 0;
//   - SILK-only configuration (TOC configurations 0..11);
//   - mono encoded content (the TOC stereo flag is clear);
//   - a mono Decoder output configuration at 8, 12, 16, 24 or 48 kHz;
//   - at least one previously normally decoded 20 ms SILK packet using the
//     same SILK bandwidth as the carrier, so the accumulated prediction,
//     synthesis, resampler and soft-clip histories exist.
//
// When the carrier contains LBRR, the redundant frame is decoded with the
// decoder's live SILK state (not a fresh temporary decoder) and pushed through
// the same resampling and integer output chain as a normal packet. It returns
// recovered=true and the number of samples per channel. The following normal
// DecodeToInt16 on the same carrier only skips the redundancy entropy region
// and decodes the carrier's own current frame; the recovered window is never
// delivered twice and each 20 ms window advances the output histories once.
//
// When the carrier has no LBRR, DecodeFEC performs the equivalent packet-loss
// concealment path as DecodePLC for the same 20 ms window and returns
// recovered=false; the resulting audio and decoder state are identical to
// calling DecodePLC from the same initial state.
//
// Packets outside the supported scope return ErrUnsupportedFEC (wrapped so
// errors.Is matches) without advancing prediction, resampler or soft-clip
// history. An output slice shorter than sampleRate/50 int16 samples is
// rejected with errOutBufferTooSmall before any state or output write.
// Structurally malformed packets are rejected by the same packet validation
// as Decode before any SILK parsing; entropy/synthesis failures follow the
// ordinary Decode error conventions.
func (d *Decoder) DecodeFEC(in []byte, out []int16) (samples int, recovered bool, err error) {
	if d.sampleRate == 0 {
		return 0, false, errInvalidSampleRate
	}
	if d.channels == 0 {
		return 0, false, errInvalidChannelCount
	}
	// The initial FEC contract covers mono encoded content rendered into a
	// mono output configuration. Stereo output mappings are out of scope and
	// must not mutate the mono recovery history.
	if d.channels != 1 {
		return 0, false, fmt.Errorf("%w: FEC recovery requires a mono output configuration", ErrUnsupportedFEC)
	}

	outputSamplesPerChannel := d.sampleRate / 50 // exactly one 20 ms window
	if len(out) < outputSamplesPerChannel {
		// Reject before touching decoder state or the caller's buffer.
		return 0, false, fmt.Errorf(
			"%w: DecodeFEC output has %d int16 samples, need %d",
			errOutBufferTooSmall,
			len(out),
			outputSamplesPerChannel,
		)
	}

	_, cfg, frame, err := validateFECCarrier(in)
	if err != nil {
		return 0, false, err
	}

	// LBRR recovers the window directly before this carrier. Its independent/
	// conditional prediction rules build on the history left by the last
	// normally decoded packet, which must be a 20 ms SILK frame of the same
	// bandwidth. A bandwidth or duration switch is an explicit rejection rather
	// than a silent history reset.
	if d.previousMode != configurationModeSilkOnly ||
		d.lastPacketFrameSamples != outputSamplesPerChannel ||
		d.lastPacketBandwidth != cfg.bandwidth() {
		return 0, false, fmt.Errorf(
			"%w: no preceding normally decoded 20 ms %s SILK packet",
			ErrUnsupportedFEC,
			cfg.bandwidth(),
		)
	}

	frameNanoseconds := cfg.frameDuration().nanoseconds()
	if !d.silkDecoder.LBRRPresence(frame, frameNanoseconds) {
		// No redundancy: the spec defines this as the equivalent PLC path.
		// Slicing to the exact 20 ms count makes this identical to a standalone
		// DecodePLC call on the same decoder state.
		if plcErr := d.DecodePLC(out[:outputSamplesPerChannel]); plcErr != nil {
			return 0, false, plcErr
		}

		return outputSamplesPerChannel, false, nil
	}

	// LBRR present: decode the redundant frame through the live SILK decoder
	// state into the internal-bandwidth scratch buffer.
	internalSamplesPerChannel := cfg.silkFrameSampleCount()
	internal := resizeFloat32Buffer(&d.silkBuffer, internalSamplesPerChannel)
	recoveredSamples, present, decodeErr := d.silkDecoder.DecodeLBRR(
		frame,
		internal,
		frameNanoseconds,
		silk.Bandwidth(cfg.bandwidth()),
	)
	if decodeErr != nil {
		return 0, true, decodeErr
	}
	if !present || recoveredSamples != internalSamplesPerChannel {
		return 0, false, fmt.Errorf("%w: LBRR header advertised a frame that did not decode", ErrUnsupportedFEC)
	}

	// Resample the recovered internal-rate window to the caller's output rate
	// through the same SILK resampler history as a normal packet, then apply
	// the integer-path soft clip with the shared clipping memory.
	d.floatBuffer = resizeFloat32Buffer(&d.floatBuffer, outputSamplesPerChannel)
	recoveredPCM := d.floatBuffer[:outputSamplesPerChannel]
	if resampleErr := d.resampleSilk(
		internal[:recoveredSamples],
		recoveredPCM,
		1,
		cfg.bandwidth(),
	); resampleErr != nil {
		return 0, true, resampleErr
	}
	softClip(recoveredPCM, 1, &d.softClipMem)
	float32ToInt16(recoveredPCM, out, outputSamplesPerChannel)

	return outputSamplesPerChannel, true, nil
}

// validateFECCarrier applies the ordinary Opus packet/TOM validation and then
// enforces the narrow DecodeFEC input contract. Structural framing errors are
// returned unwrapped-as-before (errMalformedPacket family) so callers keep
// the existing packet validation conventions; scope violations wrap
// ErrUnsupportedFEC.
func validateFECCarrier(in []byte) (tableOfContentsHeader, configuration, []byte, error) {
	if len(in) < 1 {
		return 0, 0, nil, errTooShortForTableOfContentsHeader
	}

	tocHeader := tableOfContentsHeader(in[0])
	cfg := tocHeader.configuration()

	frames, err := parsePacketFrames(in, tocHeader)
	if err != nil {
		return tocHeader, cfg, nil, err
	}

	if tocHeader.frameCode() != frameCodeOneFrame || len(frames) != 1 {
		return tocHeader, cfg, nil, fmt.Errorf(
			"%w: DecodeFEC supports one Opus frame per packet (frame code %d)",
			ErrUnsupportedFEC,
			tocHeader.frameCode(),
		)
	}
	frame := frames[0]

	if cfg.mode() != configurationModeSilkOnly {
		return tocHeader, cfg, nil, fmt.Errorf(
			"%w: DecodeFEC supports SILK-only packets, got %s",
			ErrUnsupportedFEC,
			cfg.mode(),
		)
	}
	if cfg.frameDuration() != frameDuration20ms {
		return tocHeader, cfg, nil, fmt.Errorf(
			"%w: DecodeFEC supports 20 ms frames, got %s",
			ErrUnsupportedFEC,
			cfg.frameDuration(),
		)
	}
	if tocHeader.isStereo() {
		return tocHeader, cfg, nil, fmt.Errorf("%w: DecodeFEC supports mono encoded packets", ErrUnsupportedFEC)
	}
	if cfg.silkFrameSampleCount() <= 0 {
		return tocHeader, cfg, nil, fmt.Errorf(
			"%w: DecodeFEC supports narrow/medium/wideband SILK bandwidth, got %s",
			ErrUnsupportedFEC,
			cfg.bandwidth(),
		)
	}

	return tocHeader, cfg, frame, nil
}
