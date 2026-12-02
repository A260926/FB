/*
 * Reference packet dumper built against the PRISTINE upstream ALAC codec
 * (extracted from git HEAD into tests/refsrc).  It encodes the same
 * deterministic streams as alac_parallel_test's --dump-serial mode using the
 * original serial ALACEncoder and writes records:
 *     [uint32 BE packet byte length][packet bytes] ...
 * tests/run.sh compares its output with the modified encoder's serial dump to
 * prove the refactor and the default/one-worker path are byte-identical to the
 * original implementation.
 */

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <vector>

#include "ALACEncoder.h"
#include "ALACAudioTypes.h"

#include "signal_gen.hpp"

using namespace alac_test;

static uint32_t DepthFlag( uint32_t bitDepth )
{
	switch ( bitDepth )
	{
		case 16: return 1;
		case 20: return 2;
		case 24: return 3;
		case 32: return 4;
		default:  return 1;
	}
}

int main( int argc, char ** argv )
{
	if ( argc < 3 )
	{
		std::printf( "usage: %s <out.bin> [channels] [bitDepth] [frameSize] [fullPackets] [tailFrames]\n", argv[0] );
		return 2;
	}

	const char *	outPath	= argv[1];
	StreamSpec		s;
	// argv: [0]=program [1]=out.bin [2]=channels [3]=bitDepth [4]=frameSize
	//       [5]=fullPackets [6]=tailFrames
	s.channels		= ( argc > 2 ) ? (uint32_t) std::atoi( argv[2] ) : 6;
	s.bitDepth		= ( argc > 3 ) ? (uint32_t) std::atoi( argv[3] ) : 16;
	s.frameSize		= ( argc > 4 ) ? (uint32_t) std::atoi( argv[4] ) : 512;
	s.fullPackets	= ( argc > 5 ) ? (uint32_t) std::atoi( argv[5] ) : 6;
	s.tailFrames	= ( argc > 6 ) ? (uint32_t) std::atoi( argv[6] ) : 277;

	ALACEncoder	enc;
	enc.SetFrameSize( s.frameSize );

	AudioFormatDescription	outFmt;
	std::memset( &outFmt, 0, sizeof( outFmt ) );
	outFmt.mSampleRate			= (double) s.sampleRate;
	outFmt.mFormatID			= kALACFormatAppleLossless;
	outFmt.mFormatFlags			= DepthFlag( s.bitDepth );
	outFmt.mFramesPerPacket		= s.frameSize;
	outFmt.mChannelsPerFrame	= s.channels;

	int32_t	st = enc.InitializeEncoder( outFmt );
	if ( st != ALAC_noErr )
	{
		std::printf( "InitializeEncoder failed: %d\n", (int) st );
		return 3;
	}

	AudioFormatDescription	inFmt;
	std::memset( &inFmt, 0, sizeof( inFmt ) );
	inFmt.mSampleRate			= (double) s.sampleRate;
	inFmt.mFormatID			= kALACFormatLinearPCM;
	inFmt.mBytesPerPacket		= s.PerFrameBytes();
	inFmt.mFramesPerPacket		= 1;
	inFmt.mBytesPerFrame		= s.PerFrameBytes();
	inFmt.mChannelsPerFrame	= s.channels;
	inFmt.mBitsPerChannel		= s.bitDepth;

	FILE *	f = std::fopen( outPath, "wb" );
	if ( f == nullptr )
	{
		std::printf( "cannot open %s\n", outPath );
		return 2;
	}

	const uint32_t	outCap = s.frameSize * s.channels * 8 + 65536;
	std::vector<uint8_t> writeBuf( outCap );

	for ( uint32_t p = 0; p < s.NumPackets(); p++ )
	{
		std::vector<uint8_t> inPkt = BuildPacket( s, p );
		int32_t				numBytes = (int32_t) inPkt.size();

		st = enc.Encode( inFmt, outFmt, inPkt.data(), writeBuf.data(), &numBytes );
		if ( st != ALAC_noErr )
		{
			std::printf( "encode packet %u failed: %d\n", p, (int) st );
			std::fclose( f );
			return 4;
		}

		uint32_t	len = (uint32_t) numBytes;
		uint8_t		hdr[4] = { (uint8_t)( len >> 24 ), (uint8_t)( len >> 16 ),
		                          (uint8_t)( len >> 8 ), (uint8_t) len };
		std::fwrite( hdr, 1, 4, f );
		std::fwrite( writeBuf.data(), 1, len, f );
	}

	std::fclose( f );
	std::printf( "pristine ref: %u packets (%uch/%u-bit) -> %s\n",
		s.NumPackets(), s.channels, s.bitDepth, outPath );
	return 0;
}
