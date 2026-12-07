// SPDX-FileCopyrightText: 2026 The Pion community <https://pion.ly>
// SPDX-License-Identifier: MIT

package opus

import "errors"

var (
	errTooShortForTableOfContentsHeader = errors.New("packet is too short to contain table of contents header")

	errUnsupportedFrameCode = errors.New("unsupported frame code")

	errUnsupportedConfigurationMode = errors.New("unsupported configuration mode")

	errInvalidSampleRate = errors.New("invalid sample rate")

	errInvalidChannelCount = errors.New("invalid channel count")

	errOutBufferTooSmall = errors.New("out isn't large enough")

	errMalformedPacket = errors.New("malformed packet")

	errBitrateOutOfRange = errors.New("bitrate out of range")

	errInvalidComplexity = errors.New("invalid complexity")

	errInvalidInputLength = errors.New("invalid input length")

	errInvalidFrameSize = errors.New("invalid frame size")

	errInvalidFrameByteBudget = errors.New("invalid frame byte budget")

	errInvalidPLCFrameSize = errors.New("PLC output has an unsupported duration for the previous packet mode")

	errInvalidApplication = errors.New("invalid application")

	errInvalidLossRate = errors.New("loss rate must be 0-100")

	errInvalidBandwidth = errors.New("invalid bandwidth")

	// ErrUnsupportedFEC is returned by DecodeFEC when the carrier packet or
	// the decoder history is outside the supported in-band FEC recovery
	// scope (20 ms, one Opus frame, SILK-only, mono encoding, a preceding
	// normally decoded 20 ms packet of the same SILK bandwidth, mono output).
	// Rejected calls leave prediction, resampler and soft-clip history and
	// the caller's output buffer untouched.
	ErrUnsupportedFEC = errors.New("opus: unsupported FEC recovery configuration")
)
