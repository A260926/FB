/*
 * Shared deterministic PCM signal generator for the ALAC parallel-encoder
 * offline tests and the pristine-reference packet dumper.
 *
 * The signals are built from the same channel-element layout map the encoder
 * uses: each CPE (left/right pair) carries a strong shared component plus
 * independent small differences (so L/R are correlated but not identical and
 * the matrix path is exercised), while every SCE/LFE mono element gets its
 * own periods and PRNG seed (different mono elements are uncorrelated).
 *
 * All sample values are pure integer functions of the global frame index, so
 * packet boundaries do not perturb the waveform and every build reproduces
 * the exact same bytes.
 */

#ifndef ALAC_TEST_SIGNAL_GEN_HPP
#define ALAC_TEST_SIGNAL_GEN_HPP

#include <cstdint>
#include <cstring>
#include <cmath>
#include <vector>

#include "ALACAudioTypes.h"
#include "ALACBitUtilities.h"	// ID_SCE / ID_CPE / ID_LFE

namespace alac_test {

struct StreamSpec
{
	uint32_t	channels	= 6;
	uint32_t	bitDepth	= 16;		// 16 or 24 (32 also works)
	uint32_t	frameSize	= 512;		// encoder frame size / full packet frames
	uint32_t	fullPackets	= 6;		// number of full frameSize packets
	uint32_t	tailFrames	= 277;		// trailing short packet (0 = none)
	uint32_t	sampleRate	= 48000;

	uint32_t	BytesPerSample() const { return bitDepth / 8; }
	uint32_t	FramesPerPacket( uint32_t p ) const
	{
		if ( p < fullPackets )
			return frameSize;
		return tailFrames;
	}
	uint32_t	NumPackets() const { return fullPackets + ( tailFrames != 0 ? 1 : 0 ); }
	uint32_t	TotalFrames() const { return fullPackets * frameSize + tailFrames; }
	uint32_t	PacketBytes( uint32_t frames ) const { return frames * channels * BytesPerSample(); }
	uint32_t	PerFrameBytes() const { return channels * BytesPerSample(); }
};

struct ElementGroup
{
	uint8_t		tag;
	uint32_t	startChannel;
	uint32_t	channelCount;	// 1 for SCE/LFE, 2 for CPE
	uint32_t	ordinal;		// element ordinal in canonical order
};

// Mirror of sChannelMaps[] in ALACEncoder.cpp (3-bit tag per channel field).
inline const uint32_t * ChannelMaps()
{
	static const uint32_t maps[kALACMaxChannels] =
	{
		ID_SCE,
		ID_CPE,
		(ID_CPE << 3) | (ID_SCE),
		(ID_SCE << 9) | (ID_CPE << 3) | (ID_SCE),
		(ID_CPE << 9) | (ID_CPE << 3) | (ID_SCE),
		(ID_SCE << 15) | (ID_CPE << 9) | (ID_CPE << 3) | (ID_SCE),
		(ID_SCE << 18) | (ID_SCE << 15) | (ID_CPE << 9) | (ID_CPE << 3) | (ID_SCE),
		(ID_SCE << 21) | (ID_CPE << 15) | (ID_CPE << 9) | (ID_CPE << 3) | (ID_SCE)
	};
	return maps;
}

inline std::vector<ElementGroup> LayoutGroups( uint32_t channels )
{
	std::vector<ElementGroup>	groups;
	const uint32_t				map = ChannelMaps()[channels - 1];
	uint32_t					ordinal = 0;

	for ( uint32_t c = 0; c < channels; )
	{
		uint32_t	tag = ( map & ( 0x7ul << ( c * 3 ) ) ) >> ( c * 3 );
		ElementGroup g;
		g.tag = (uint8_t) tag;
		g.startChannel = c;
		g.ordinal = ordinal++;
		if ( tag == ID_CPE )
		{
			g.channelCount = 2;
			c += 2;
		}
		else
		{
			// ID_SCE and ID_LFE are both single-channel elements.
			g.channelCount = 1;
			c += 1;
		}
		groups.push_back( g );
	}
	return groups;
}

// Deterministic 64-bit mixer used for per-sample pseudo noise.
inline uint32_t Hash32( uint64_t x )
{
	x += 0x9e3779b97f4a7c15ULL;
	x = ( x ^ ( x >> 30 ) ) * 0xbf58476d1ce4e5b9ULL;
	x = ( x ^ ( x >> 27 ) ) * 0x94d049bb133111ebULL;
	return (uint32_t)( x ^ ( x >> 31 ) );
}

// Triangle wave in [-1000, +1000] with the given period in frames.
inline int32_t Triangle( int64_t t, int32_t period )
{
	int32_t	p = (int32_t)( t % period );
	int32_t	h = period / 2;
	if ( h <= 0 ) h = 1;
	if ( p < h )
		return -1000 + ( 2000 * p / h );
	int32_t	den = period - h;
	if ( den <= 0 ) den = 1;
	return 1000 - ( 2000 * ( p - h ) / den );
}

inline int32_t PseudoNoise( uint32_t seed, uint64_t g, int32_t range )
{
	uint32_t	h = Hash32( (uint64_t) seed * 0x9e3779b1u + g * 0x5bf03635u );
	return (int32_t)( h % (uint32_t) range ) - range / 2;
}

inline int32_t ClampSample( int64_t v, int32_t fullScale )
{
	if ( v > fullScale ) v = fullScale;
	if ( v < -fullScale ) v = -fullScale;
	return (int32_t) v;
}

// Signed sample value for one channel at global frame g.
//   group  : the layout element owning this channel
//   isLeft : for a CPE pair, true = first channel (L), false = second (R)
inline int32_t ChannelSample( const StreamSpec & spec, const ElementGroup & group,
                              uint32_t channelInGroup, uint64_t g )
{
	const int32_t	full = (int32_t)( ( 1ULL << ( spec.bitDepth - 1 ) ) - 1 );
	const uint32_t	e = group.ordinal;

	if ( group.tag == ID_CPE )
	{
		// Strong shared L/R component (two tones) plus independent small
		// differences: correlated pair, non-identical channels.
		const int32_t	A = full * 6 / 10;
		int32_t			shared = ( A * Triangle( (int64_t) g + (int64_t) e * 31, 120 + (int32_t) e * 17 ) ) / 1000
		                       + ( A * 3 / 10 * Triangle( (int64_t) g + (int64_t) e * 53, 47 + (int32_t) e * 7 ) ) / 1000;

		const uint32_t	seedBase = 0x5151u + e * 7919u;
		const uint32_t	seedDiff = ( channelInGroup == 0 ) ? seedBase + 11u : seedBase + 29u;
		int32_t			diff = ( full * 3 / 100 ) * PseudoNoise( seedDiff, g, 2000 ) / 1000;

		return ClampSample( (int64_t) shared + diff, full );
	}

	// Mono element (SCE center/surround-back or LFE): independent tone
	// periods and noise seed per element so distinct mono elements are
	// uncorrelated.  LFE is slightly band-limited/quieter.
	const int32_t	amp = ( group.tag == ID_LFE ) ? full * 55 / 100 : full * 75 / 100;
	const int32_t	period1 = 97 + (int32_t) e * 37;
	const int32_t	period2 = 211 + (int32_t) e * 53;

	int32_t	v = ( amp * Triangle( (int64_t) g + (int64_t) e * 101, period1 ) ) / 1000
	       + ( amp * 4 / 10 * Triangle( (int64_t) g + (int64_t) e * 17, period2 ) ) / 1000
	       + ( full * 2 / 100 ) * PseudoNoise( 0x1000u + e * 104729u, g, 2000 ) / 1000;

	return ClampSample( v, full );
}

inline void WriteSampleLE( uint8_t * dst, uint32_t bitDepth, int32_t value )
{
	uint32_t	u = (uint32_t) value;
	if ( bitDepth == 16 )
	{
		dst[0] = (uint8_t) u;
		dst[1] = (uint8_t)( u >> 8 );
	}
	else if ( bitDepth == 24 )
	{
		dst[0] = (uint8_t) u;
		dst[1] = (uint8_t)( u >> 8 );
		dst[2] = (uint8_t)( u >> 16 );
	}
	else // 32
	{
		for ( uint32_t i = 0; i < 4; i++ )
			dst[i] = (uint8_t)( u >> ( 8 * i ) );
	}
}

// Build the interleaved packed PCM bytes for one packet.  Packet p contains
// FramesPerPacket(p) frames drawn from the continuous global timeline.
inline std::vector<uint8_t> BuildPacket( const StreamSpec & spec, uint32_t p,
                                        const std::vector<ElementGroup> * groupsIn = nullptr )
{
	const std::vector<ElementGroup>	ownGroups = LayoutGroups( spec.channels );
	const std::vector<ElementGroup> &	groups = groupsIn ? *groupsIn : ownGroups;

	const uint32_t	frames = spec.FramesPerPacket( p );
	const uint32_t	bps = spec.BytesPerSample();
	std::vector<uint8_t>	pcm( spec.PacketBytes( frames ), 0 );

	uint64_t	g0 = (uint64_t) p * spec.frameSize;	// tail packet starts after full packets
	if ( p >= spec.fullPackets )
		g0 = (uint64_t) spec.fullPackets * spec.frameSize;

	for ( uint32_t i = 0; i < frames; i++ )
	{
		uint64_t	g = g0 + i;
		for ( const ElementGroup & grp : groups )
		{
			for ( uint32_t k = 0; k < grp.channelCount; k++ )
			{
				uint32_t	channel = grp.startChannel + k;
				int32_t		sample = ChannelSample( spec, grp, k, g );
				uint8_t *	dst = pcm.data() + ( ( (size_t) i * spec.channels + channel ) * bps );
				WriteSampleLE( dst, spec.bitDepth, sample );
			}
		}
	}

	return pcm;
}

// ---- tiny statistics helpers used by the signal-property checks ----
inline double MeanDouble( const std::vector<double> & x )
{
	double	s = 0.0;
	for ( double v : x ) s += v;
	return s / (double) x.size();
}

inline double Pearson( const std::vector<double> & a, const std::vector<double> & b )
{
	const double	ma = MeanDouble( a ), mb = MeanDouble( b );
	double			ca = 0.0, cb = 0.0, cab = 0.0;
	for ( size_t i = 0; i < a.size(); i++ )
	{
		double	da = a[i] - ma, db = b[i] - mb;
		ca += da * da; cb += db * db; cab += da * db;
	}
	if ( ca <= 0.0 || cb <= 0.0 )
		return 0.0;
	return cab / ( sqrt( ca ) * sqrt( cb ) );
}

} // namespace alac_test

#endif // ALAC_TEST_SIGNAL_GEN_HPP
