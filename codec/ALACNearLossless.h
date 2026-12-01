/*
	File:		ALACNearLossless.h

	Bounded-error ("near lossless") search encoder for 16-bit signed mono PCM.
	The produced packet is an ordinary ALAC mono packet that the existing
	ALACDecoder reads without any modification.
*/

#ifndef _ALACNEARLOSSLESS_H
#define _ALACNEARLOSSLESS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
	Encode one mono packet.

	outBuffer      destination for the complete packet (may be written only on success)
	outCapacity    bytes available at outBuffer
	input          numSamples interleaved/contiguous 16-bit signed samples (mono)
	numSamples     samples in this packet, must satisfy 8 <= numSamples <= frameSize
	frameSize      configured ALAC frame length, must satisfy 8 <= frameSize <= 4096
	maxError       maximum absolute per-sample reconstruction error, 0..3
	beamWidth      number of surviving search paths, 1..64
	outBytes       receives the produced packet size on success

	Returns ALAC_noErr (0) on success, or a kALAC_* error.  Nothing outside
	the function, other than outBuffer on success, is modified.
*/
int32_t ALACNearLosslessEncodeMonoPacket(uint8_t * outBuffer, uint32_t outCapacity,
										 const int16_t * input, uint32_t numSamples,
										 uint32_t frameSize, uint32_t maxError,
										 uint32_t beamWidth, uint32_t * outBytes);

#ifdef __cplusplus
}
#endif

#endif /* _ALACNEARLOSSLESS_H */
