/*
 * Offline tests for optional intra-packet parallel ALAC element encoding.
 *
 * Coverage:
 *   - 5.1 (6ch) and 7/8-channel layouts, 16-bit and 24-bit (plus a 32-bit
 *     smoke case), full packets followed by a short trailing packet.
 *   - Deterministic signals: each CPE pair's L/R are strongly correlated but
 *     not identical; distinct SCE/LFE mono elements are uncorrelated.
 *   - Serial (default / workers=1 legacy path) vs multi-worker thread pool vs
 *     scripted completion orders vs a real-thread late-task scheduler:
 *     every whole packet must be byte-identical and decode back to the exact
 *     source PCM.
 *   - Controllable failures (a task-local error, incl. a late finishing task
 *     that fails after the others): Encode must fail atomically, leave the
 *     output/length/statistics/prediction history untouched, and a retry of
 *     the same packet must produce the serial reference bytes and keep the
 *     rest of the stream identical.
 *   - Several independent encoders interleaved, including one shared scheduler
 *     pool, must not interfere through workspaces or history.
 *
 * Exit code 0 = all checks passed.
 */

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <string>
#include <thread>
#include <functional>

// Expose the encoder's protected state for the atomic-commit assertions.
// Access specifiers do not affect class layout, and ALACEncoder.cpp is
// compiled normally; this only lets the test read committed history.
#define protected public
#include "ALACEncoder.h"
#undef protected

#include "ALACParallel.h"
#include "ALACDecoder.h"
#include "ALACBitUtilities.h"

#include "signal_gen.hpp"

using namespace alac_test;

// ---------------------------------------------------------------------------
// minimal test harness
// ---------------------------------------------------------------------------
static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond) do { \
	++g_checks; \
	if ( !(cond) ) { ++g_failures; \
		std::printf( "  [FAIL] %s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond ); } \
} while ( 0 )

#define CHECK_EQ( a, b ) do { \
	++g_checks; \
	if ( !((a) == (b)) ) { ++g_failures; \
		std::printf( "  [FAIL] %s:%d: %s == %s  (%lld vs %lld)\n", \
			__FILE__, __LINE__, #a, #b, (long long)(a), (long long)(b) ); } \
} while ( 0 )

struct TestCase
{
	const char *	name;
	void ( * fn )();
};

// ---------------------------------------------------------------------------
// format / encoder helpers
// ---------------------------------------------------------------------------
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

static AudioFormatDescription MakeInputFormat( const StreamSpec & s )
{
	AudioFormatDescription	f;
	std::memset( &f, 0, sizeof( f ) );
	f.mSampleRate			= (double) s.sampleRate;
	f.mFormatID				= kALACFormatLinearPCM;
	f.mFormatFlags			= 0;	// native (little-endian on this host) packed integer
	f.mBytesPerPacket		= s.PerFrameBytes();	// bytes per one frame across all channels
	f.mFramesPerPacket		= 1;
	f.mBytesPerFrame		= s.PerFrameBytes();
	f.mChannelsPerFrame		= s.channels;
	f.mBitsPerChannel		= s.bitDepth;
	return f;
}

static AudioFormatDescription MakeOutputFormat( const StreamSpec & s )
{
	AudioFormatDescription	f;
	std::memset( &f, 0, sizeof( f ) );
	f.mSampleRate			= (double) s.sampleRate;
	f.mFormatID				= kALACFormatAppleLossless;
	f.mFormatFlags			= DepthFlag( s.bitDepth );	// InitializeEncoder switch
	f.mFramesPerPacket		= s.frameSize;
	f.mChannelsPerFrame		= s.channels;
	return f;
}

struct EncoderHarness
{
	StreamSpec						spec;
	ALACEncoder						enc;
	std::vector<std::vector<uint8_t>>	input;
	std::vector<std::vector<uint8_t>>	output;
	std::vector<int32_t>			status;
	std::vector<int32_t>			ioBytes;
	std::vector<uint8_t>			cookie;
	uint32_t						outCap;

	EncoderHarness( const StreamSpec & s, uint32_t workers = 0,
	                ALACElementScheduler * scheduler = nullptr, bool fast = false )
		: spec( s ), outCap( s.frameSize * s.channels * 8 + 65536 )
	{
		enc.SetFrameSize( s.frameSize );
		enc.SetParallelWorkers( workers );
		if ( scheduler != nullptr )
			enc.SetElementScheduler( scheduler );
		enc.SetFastMode( fast );

		AudioFormatDescription	outFmt = MakeOutputFormat( s );
		int32_t					st = enc.InitializeEncoder( outFmt );
		CHECK_EQ( st, ALAC_noErr );

		uint32_t	cookieSize = enc.GetMagicCookieSize( s.channels );
		cookie.resize( cookieSize );
		uint32_t	got = cookieSize;
		enc.GetMagicCookie( cookie.data(), &got );
		cookie.resize( got );

		const uint32_t n = s.NumPackets();
		input.resize( n );
		output.resize( n );
		status.assign( n, ALAC_noErr );
		ioBytes.assign( n, 0 );
		for ( uint32_t p = 0; p < n; p++ )
			input[p] = BuildPacket( s, p );
	}

	int32_t EncodePacket( uint32_t p )
	{
		output[p].assign( outCap, 0xCC );	// sentinel fill: failed packets must not publish
		int32_t	numBytes = (int32_t) input[p].size();

		AudioFormatDescription	inFmt  = MakeInputFormat( spec );
		AudioFormatDescription	outFmt = MakeOutputFormat( spec );
		int32_t					st = enc.Encode( inFmt, outFmt, input[p].data(), output[p].data(), &numBytes );

		status[p]	= st;
		ioBytes[p]	= numBytes;
		if ( st == ALAC_noErr )
			output[p].resize( (size_t) numBytes );
		return st;
	}

	void EncodeAll()
	{
		for ( uint32_t p = 0; p < spec.NumPackets(); p++ )
			EncodePacket( p );
	}

	std::vector<uint8_t> CurrentCookie()
	{
		uint32_t	size = enc.GetMagicCookieSize( spec.channels );
		std::vector<uint8_t> c( size );
		uint32_t	got = size;
		enc.GetMagicCookie( c.data(), &got );
		c.resize( got );
		return c;
	}
};

// Decode every packet of a stream with one fresh decoder and require exact PCM.
static bool DecodeStreamExact( const EncoderHarness & h, const char * label )
{
	ALACDecoder	dec;
	int32_t		st = dec.Init( (void *) h.cookie.data(), (uint32_t) h.cookie.size() );
	if ( st != ALAC_noErr )
	{
		std::printf( "  [FAIL] %s: decoder Init failed %d\n", label, (int) st );
		return false;
	}

	bool	ok = true;
	for ( uint32_t p = 0; p < h.spec.NumPackets(); p++ )
	{
		const uint32_t	frames = h.spec.FramesPerPacket( p );
		std::vector<uint8_t>	pkt = h.output[p];
		pkt.resize( pkt.size() + 16, 0 );	// small over-read slack for the bit reader

		BitBuffer	bits;
		BitBufferInit( &bits, pkt.data(), (uint32_t) h.output[p].size() );

		std::vector<uint8_t>	pcm( h.spec.PacketBytes( frames ), 0xAB );
		uint32_t				outSamples = 0;
		st = dec.Decode( &bits, pcm.data(), frames, h.spec.channels, &outSamples );

		if ( st != ALAC_noErr || outSamples != frames || pcm != h.input[p] )
		{
			std::printf( "  [FAIL] %s packet %u: decode st=%d out=%u (want %u) pcmExact=%d\n",
				label, p, (int) st, outSamples, frames, (int)( pcm == h.input[p] ) );
			ok = false;
		}
	}
	return ok;
}

static void CompareStreamsByteExact( EncoderHarness & expected, EncoderHarness & actual,
                                     const char * label )
{
	CHECK_EQ( expected.spec.NumPackets(), actual.spec.NumPackets() );
	for ( uint32_t p = 0; p < expected.spec.NumPackets(); p++ )
	{
		CHECK_EQ( expected.status[p], ALAC_noErr );
		CHECK_EQ( actual.status[p], ALAC_noErr );
		if ( actual.status[p] != ALAC_noErr )
		{
			std::printf( "  [FAIL] %s packet %u encode status %d\n", label, p, (int) actual.status[p] );
			continue;
		}
		CHECK_EQ( expected.output[p].size(), actual.output[p].size() );
		if ( expected.output[p].size() == actual.output[p].size() &&
			 std::memcmp( expected.output[p].data(), actual.output[p].data(), expected.output[p].size() ) != 0 )
		{
			std::printf( "  [FAIL] %s packet %u: %zu bytes differ from serial\n",
				label, p, expected.output[p].size() );
			uint32_t shown = 0;
			for ( size_t i = 0; i < expected.output[p].size() && shown < 16; i++ )
			{
				if ( expected.output[p][i] != actual.output[p][i] )
				{
					std::printf( "    first diff at byte %zu: serial=%02x parallel=%02x\n",
						i, expected.output[p][i], actual.output[p][i] );
					shown++;
				}
			}
			++g_failures;
			++g_checks;
		}
	}

	// The statistics embedded in the magic cookie (maxFrameBytes etc.) must
	// be identical once the full streams have committed.
	std::vector<uint8_t> ce = expected.CurrentCookie();
	std::vector<uint8_t> ca = actual.CurrentCookie();
	CHECK( ce == ca );
	CHECK_EQ( expected.enc.mTotalBytesGenerated, actual.enc.mTotalBytesGenerated );
	CHECK_EQ( expected.enc.mMaxFrameBytes, actual.enc.mMaxFrameBytes );
}

// ---------------------------------------------------------------------------
// test schedulers
// ---------------------------------------------------------------------------

// Runs element jobs in scripted permutations (cycled per packet), with an
// optional injected task failure on a chosen packet/element.  Because the
// scheduler is deterministic and inline, completion order is fully controlled.
class ScriptedScheduler : public ALACElementScheduler
{
	public:
		uint32_t							packetIndex = 0;
		std::vector<std::vector<uint32_t>>	orders;
		int32_t								faultJob		= -1;
		uint32_t							faultPacket		= 0xFFFFFFFFu;
		uint32_t							faultCode		= (uint32_t) kALAC_ParamError;

		int32_t RunAll( ALACElementJob * jobs, uint32_t n ) override
		{
			std::vector<uint8_t>	seen( n, 0 );
			std::vector<uint32_t>	order;
			if ( !orders.empty() )
				order = orders[packetIndex % orders.size()];

			for ( uint32_t idx : order )
			{
				if ( idx < n && !seen[idx] )
				{
					seen[idx] = 1;
					RunOne( jobs, idx );
				}
			}
			for ( uint32_t i = 0; i < n; i++ )
				if ( !seen[i] )
					RunOne( jobs, i );

			for ( uint32_t i = 0; i < n; i++ )
				if ( jobs[i].status != ALAC_noErr )
					return jobs[i].status;
			return ALAC_noErr;
		}

		void RunOne( ALACElementJob * jobs, uint32_t idx )
		{
			if ( (int32_t) idx == faultJob && packetIndex == faultPacket )
				jobs[idx].faultStatus = faultCode;	// local task error before any work
			jobs[idx].Run();
		}
};

static std::vector<uint32_t> ReverseOrder( uint32_t n )
{
	std::vector<uint32_t> o( n );
	for ( uint32_t i = 0; i < n; i++ )
		o[i] = n - 1 - i;
	return o;
}

static std::vector<uint32_t> RotateOrder( uint32_t n, uint32_t shift )
{
	std::vector<uint32_t> o( n );
	for ( uint32_t i = 0; i < n; i++ )
		o[i] = ( i + shift ) % n;
	return o;
}

// Real-thread scheduler: every element except `lateJob` runs on its own
// thread concurrently; the designated late element runs only after all the
// others have joined.  Optionally it fails on one scripted packet, modelling
// a late task error.
class LateCompletionScheduler : public ALACElementScheduler
{
	public:
		uint32_t	lateJob		= 0;
		bool		injectFault	= false;
		uint32_t	packetIndex	= 0;
		uint32_t	faultPacket	= 0xFFFFFFFFu;

		int32_t RunAll( ALACElementJob * jobs, uint32_t n ) override
		{
			std::vector<std::thread>	threads;
			std::vector<int32_t>		results( n, ALAC_noErr );

			for ( uint32_t i = 0; i < n; i++ )
			{
				if ( i == lateJob )
					continue;
				threads.emplace_back( [&, i]() { results[i] = jobs[i].Run(); } );
			}
			for ( std::thread & t : threads )
				t.join();

			if ( injectFault && packetIndex == faultPacket )
				jobs[lateJob].faultStatus = (uint32_t) kALAC_ParamError;
			results[lateJob] = jobs[lateJob].Run();

			for ( uint32_t r : results )
				if ( r != ALAC_noErr )
					return r;
			return ALAC_noErr;
		}
};

// ---------------------------------------------------------------------------
// signal property checks
// ---------------------------------------------------------------------------
static void TestSignalProperties()
{
	std::printf( "  -- signal correlation properties\n" );
	const uint32_t depths[] = { 16, 24 };
	const uint32_t chs[]	= { 6, 7, 8 };

	for ( uint32_t depth : depths )
	{
		for ( uint32_t ch : chs )
		{
			StreamSpec	s;
			s.channels = ch; s.bitDepth = depth; s.frameSize = 256;
			s.fullPackets = 2; s.tailFrames = 100;

			std::vector<ElementGroup>	groups = LayoutGroups( ch );
			const uint32_t				total = s.TotalFrames();
			std::vector<std::vector<double>> samples( ch );
			for ( uint32_t c = 0; c < ch; c++ )
				samples[c].reserve( total );

			for ( uint64_t g = 0; g < total; g++ )
			{
				for ( const ElementGroup & grp : groups )
					for ( uint32_t k = 0; k < grp.channelCount; k++ )
						samples[grp.startChannel + k].push_back(
							(double) ChannelSample( s, grp, k, g ) );
			}

			for ( const ElementGroup & grp : groups )
			{
				if ( grp.tag == ID_CPE )
				{
					double	r = Pearson( samples[grp.startChannel], samples[grp.startChannel + 1] );
					CHECK( r > 0.90 );
					// and the pair is not literally identical
					double	diffSum = 0.0;
					for ( size_t i = 0; i < samples[grp.startChannel].size(); i++ )
						diffSum += std::fabs( samples[grp.startChannel][i] - samples[grp.startChannel + 1][i] );
					CHECK( diffSum > 0.0 );
					if ( r <= 0.90 )
						std::printf( "    ch=%u depth=%u CPE@%u correlation=%.4f\n", ch, depth, grp.startChannel, r );
				}
			}

			// distinct mono elements must be uncorrelated (loose bound)
			std::vector<const ElementGroup *> monos;
			for ( const ElementGroup & grp : groups )
				if ( grp.tag != ID_CPE )
					monos.push_back( &grp );
			for ( size_t a = 0; a < monos.size(); a++ )
			{
				for ( size_t b = a + 1; b < monos.size(); b++ )
				{
					double	r = Pearson( samples[monos[a]->startChannel], samples[monos[b]->startChannel] );
					CHECK( std::fabs( r ) < 0.75 );
					if ( std::fabs( r ) >= 0.75 )
						std::printf( "    ch=%u depth=%u mono %u vs %u correlation=%.4f\n",
							ch, depth, monos[a]->startChannel, monos[b]->startChannel, r );
				}
			}
		}
	}
}

// ---------------------------------------------------------------------------
// main byte-identity / PCM matrix
// ---------------------------------------------------------------------------
static void TestByteIdentityMatrix()
{
	const struct Cfg { uint32_t ch, depth; } cfgs[] =
	{
		{ 6, 16 }, { 6, 24 },
		{ 7, 16 }, { 7, 24 },
		{ 8, 16 }, { 8, 24 },
		{ 6, 32 },	// bonus: 32-bit path shifts two bytes
	};

	for ( const Cfg & cfg : cfgs )
	{
		StreamSpec	s;
		s.channels = cfg.ch;
		s.bitDepth = cfg.depth;
		s.frameSize = 512;
		s.fullPackets = 6;
		s.tailFrames = 277;

		const uint32_t nElements = (uint32_t) LayoutGroups( s.channels ).size();

		std::printf( "  -- %uch %u-bit, %u packets, %u elements\n",
			cfg.ch, cfg.depth, s.NumPackets(), nElements );

		EncoderHarness serial( s, 0 );					// default legacy path
		EncoderHarness oneWorker( s, 1 );				// explicit single worker -> legacy
		EncoderHarness pool4( s, 4 );					// built-in fixed pool

		ScriptedScheduler scripted;
		scripted.orders.push_back( ReverseOrder( nElements ) );
		scripted.orders.push_back( RotateOrder( nElements, 1 ) );
		scripted.orders.push_back( RotateOrder( nElements, nElements >= 2 ? nElements - 1 : 0 ) );
		EncoderHarness ordered( s, 0, &scripted );		// controlled completion order

		LateCompletionScheduler late;
		late.lateJob = nElements - 1;					// last element is LFE in all layouts
		EncoderHarness lateH( s, 0, &late );			// real threads, LFE finishes last

		serial.EncodeAll();
		oneWorker.EncodeAll();
		pool4.EncodeAll();
		for ( uint32_t p = 0; p < s.NumPackets(); p++ )
		{
			scripted.packetIndex = p;
			ordered.EncodePacket( p );
		}
		lateH.EncodeAll();

		CompareStreamsByteExact( serial, oneWorker,   "workers=1" );
		CompareStreamsByteExact( serial, pool4,       "pool4" );
		CompareStreamsByteExact( serial, ordered,     "scripted-order" );
		CompareStreamsByteExact( serial, lateH,       "late-thread" );

		CHECK( DecodeStreamExact( serial, "serial" ) );
		CHECK( DecodeStreamExact( pool4, "pool4" ) );
		CHECK( DecodeStreamExact( ordered, "scripted" ) );
		CHECK( DecodeStreamExact( lateH, "late-thread" ) );
	}
}

// ---------------------------------------------------------------------------
// failure atomicity + retry (deterministic scheduler)
// ---------------------------------------------------------------------------
static std::vector<uint8_t> SnapshotEncoderState( ALACEncoder * e, uint32_t channels )
{
	std::vector<uint8_t> snap;
	// mLastMixRes and the coef blocks are only initialized/used for the
	// encoder's channel count; copy exactly those slots so unused stack
	// storage cannot make two independent encoders look different.
	snap.insert( snap.end(), (const uint8_t *) &e->mLastMixRes[0],
	                        (const uint8_t *) &e->mLastMixRes[channels] );
	const size_t	coefSlotBytes = sizeof( e->mCoefsU[0] );	// [kALACMaxSearches][kALACMaxCoefs]
	snap.insert( snap.end(), (const uint8_t *) e->mCoefsU,
	                        (const uint8_t *) e->mCoefsU + coefSlotBytes * channels );
	snap.insert( snap.end(), (const uint8_t *) e->mCoefsV,
	                        (const uint8_t *) e->mCoefsV + coefSlotBytes * channels );
	snap.insert( snap.end(), (const uint8_t *) &e->mTotalBytesGenerated,
	                        (const uint8_t *) &e->mTotalBytesGenerated + sizeof( e->mTotalBytesGenerated ) );
	snap.insert( snap.end(), (const uint8_t *) &e->mMaxFrameBytes,
	                        (const uint8_t *) &e->mMaxFrameBytes + sizeof( e->mMaxFrameBytes ) );
	return snap;
}

static void TestFailureAtomicityAndRetry()
{
	std::printf( "  -- deterministic task failure, late element, retry\n" );

	StreamSpec	s;
	s.channels = 6; s.bitDepth = 16; s.frameSize = 512;
	s.fullPackets = 6; s.tailFrames = 277;
	const uint32_t	nElements = (uint32_t) LayoutGroups( s.channels ).size();
	const uint32_t	faultPacket = 2;
	const uint32_t	faultJob = nElements - 1;	// LFE (canonical last)

	EncoderHarness	ref( s, 0 );
	ref.EncodeAll();
	CHECK( DecodeStreamExact( ref, "ref-serial" ) );

	ScriptedScheduler	sched;
	sched.orders.push_back( ReverseOrder( nElements ) );	// faulted job is dispatched first in reverse
	sched.faultJob = (int32_t) faultJob;
	sched.faultPacket = faultPacket;

	EncoderHarness	bad( s, 0, &sched );

	for ( uint32_t p = 0; p < faultPacket; p++ )
	{
		sched.packetIndex = p;
		CHECK_EQ( bad.EncodePacket( p ), ALAC_noErr );
		CHECK( bad.output[p] == ref.output[p] );
	}

	// snapshot committed state immediately before the failing packet
	std::vector<uint8_t> before = SnapshotEncoderState( &bad.enc, s.channels );
	const uint32_t	bytesBefore = bad.enc.mTotalBytesGenerated;

	sched.packetIndex = faultPacket;
	int32_t failSt = bad.EncodePacket( faultPacket );
	CHECK_EQ( failSt, (int32_t) kALAC_ParamError );

	// visible output must not have been published: length stays the input size
	CHECK_EQ( bad.ioBytes[faultPacket], (int32_t) bad.input[faultPacket].size() );
	// and the caller's output buffer keeps its sentinel (no assembly happened)
	bool	sentinelIntact = true;
	for ( uint8_t b : bad.output[faultPacket] )
		if ( b != 0xCC ) { sentinelIntact = false; break; }
	CHECK( sentinelIntact );

	// committed history / statistics unchanged by the failed packet
	std::vector<uint8_t> after = SnapshotEncoderState( &bad.enc, s.channels );
	CHECK( after == before );
	CHECK_EQ( bad.enc.mTotalBytesGenerated, bytesBefore );

	// retry the same packet with the fault cleared -> must match serial reference
	sched.faultPacket = 0xFFFFFFFFu;
	sched.faultJob = -1;
	sched.packetIndex = faultPacket;
	CHECK_EQ( bad.EncodePacket( faultPacket ), ALAC_noErr );
	CHECK( bad.output[faultPacket] == ref.output[faultPacket] );
	CHECK_EQ( bad.enc.mTotalBytesGenerated,
	          bytesBefore + (uint32_t) bad.output[faultPacket].size() );

	// remaining packets continue from the correctly committed state
	for ( uint32_t p = faultPacket + 1; p < s.NumPackets(); p++ )
	{
		sched.packetIndex = p;
		CHECK_EQ( bad.EncodePacket( p ), ALAC_noErr );
		CHECK( bad.output[p] == ref.output[p] );
	}

	// the whole fault-then-retry stream decodes to the original PCM
	CHECK( DecodeStreamExact( bad, "fault-retry" ) );

	// final committed history must equal the clean serial reference encoder's
	std::vector<uint8_t> refState = SnapshotEncoderState( &ref.enc, s.channels );
	std::vector<uint8_t> badState = SnapshotEncoderState( &bad.enc, s.channels );
	CHECK( refState == badState );
}

// ---------------------------------------------------------------------------
// real-thread late failure + retry
// ---------------------------------------------------------------------------
static void TestThreadedLateFailureRetry()
{
	std::printf( "  -- real-thread late task failure and retry (8ch/24-bit)\n" );

	StreamSpec	s;
	s.channels = 8; s.bitDepth = 24; s.frameSize = 256;
	s.fullPackets = 5; s.tailFrames = 211;
	const uint32_t	nElements = (uint32_t) LayoutGroups( s.channels ).size();
	const uint32_t	faultPacket = 3;
	const uint32_t	lateJob = nElements - 1;	// LFE

	EncoderHarness	refSerial( s, 0 );
	refSerial.EncodeAll();

	LateCompletionScheduler	sched;
	sched.lateJob = lateJob;
	sched.injectFault = true;
	sched.faultPacket = faultPacket;

	EncoderHarness	bad( s, 0, &sched );
	for ( uint32_t p = 0; p < faultPacket; p++ )
	{
		sched.packetIndex = p;
		CHECK_EQ( bad.EncodePacket( p ), ALAC_noErr );
	}

	std::vector<uint8_t> before = SnapshotEncoderState( &bad.enc, s.channels );
	sched.packetIndex = faultPacket;
	int32_t failSt = bad.EncodePacket( faultPacket );
	CHECK_EQ( failSt, (int32_t) kALAC_ParamError );
	CHECK_EQ( bad.ioBytes[faultPacket], (int32_t) bad.input[faultPacket].size() );
	std::vector<uint8_t> after = SnapshotEncoderState( &bad.enc, s.channels );
	CHECK( after == before );

	// clear the fault and retry; the late job now runs successfully after peers
	sched.injectFault = false;
	sched.packetIndex = faultPacket;
	CHECK_EQ( bad.EncodePacket( faultPacket ), ALAC_noErr );
	CHECK( bad.output[faultPacket] == refSerial.output[faultPacket] );

	for ( uint32_t p = faultPacket + 1; p < s.NumPackets(); p++ )
	{
		sched.packetIndex = p;
		CHECK_EQ( bad.EncodePacket( p ), ALAC_noErr );
	}

	for ( uint32_t p = 0; p < s.NumPackets(); p++ )
		CHECK( bad.output[p] == refSerial.output[p] );
	CHECK( DecodeStreamExact( bad, "threaded-fault-retry" ) );
}

// ---------------------------------------------------------------------------
// interleaved independent encoders + shared scheduler pool
// ---------------------------------------------------------------------------
static void TestInterleavedEncoders()
{
	std::printf( "  -- interleaved independent encoders and shared pool\n" );

	struct SpecDef { uint32_t ch, depth; };
	const SpecDef defs[] = { { 6, 16 }, { 7, 24 }, { 8, 16 } };

	// serial oracles
	StreamSpec specs[3];
	EncoderHarness * refs[3] = { nullptr, nullptr, nullptr };
	for ( uint32_t i = 0; i < 3; i++ )
	{
		specs[i].channels = defs[i].ch;
		specs[i].bitDepth = defs[i].depth;
		specs[i].frameSize = 256;
		specs[i].fullPackets = 5;
		specs[i].tailFrames = 137 + i * 37;
		refs[i] = new EncoderHarness( specs[i], 0 );
		refs[i]->EncodeAll();
		CHECK( DecodeStreamExact( *refs[i], "interleave-ref" ) );
	}

	// three encoders each with their own internal 4-worker pool, interleaved
	EncoderHarness * paral[3] = { nullptr, nullptr, nullptr };
	for ( uint32_t i = 0; i < 3; i++ )
		paral[i] = new EncoderHarness( specs[i], 4 );

	const uint32_t maxPkts = 7;
	for ( uint32_t p = 0; p < maxPkts; p++ )
	{
		for ( uint32_t i = 0; i < 3; i++ )
		{
			if ( p < specs[i].NumPackets() )
			{
				CHECK_EQ( paral[i]->EncodePacket( p ), ALAC_noErr );
				CHECK( paral[i]->output[p] == refs[i]->output[p] );
			}
		}
	}
	for ( uint32_t i = 0; i < 3; i++ )
		CHECK( DecodeStreamExact( *paral[i], "interleave-parallel" ) );

	// one shared scheduler pool used by two independent encoders, interleaved
	ALACThreadPoolScheduler	sharedPool( 4 );
	EncoderHarness * sharedA = new EncoderHarness( specs[0], 0, &sharedPool );
	EncoderHarness * sharedB = new EncoderHarness( specs[1], 0, &sharedPool );
	for ( uint32_t p = 0; p < maxPkts; p++ )
	{
		if ( p < specs[0].NumPackets() )
		{
			CHECK_EQ( sharedA->EncodePacket( p ), ALAC_noErr );
			CHECK( sharedA->output[p] == refs[0]->output[p] );
		}
		if ( p < specs[1].NumPackets() )
		{
			CHECK_EQ( sharedB->EncodePacket( p ), ALAC_noErr );
			CHECK( sharedB->output[p] == refs[1]->output[p] );
		}
	}
	CHECK( DecodeStreamExact( *sharedA, "shared-pool-A" ) );
	CHECK( DecodeStreamExact( *sharedB, "shared-pool-B" ) );

	// cleanup (pool must outlive the harnesses that reference it)
	delete sharedA;
	delete sharedB;
	for ( uint32_t i = 0; i < 3; i++ ) { delete paral[i]; delete refs[i]; }
}

// ---------------------------------------------------------------------------
// dump mode: write serial packets in the record format shared with ref_dump
// ---------------------------------------------------------------------------
static int DumpSerial( int argc, char ** argv )
{
	const char *	outPath = argv[2];
	uint32_t		ch = ( argc > 3 ) ? (uint32_t) std::atoi( argv[3] ) : 6;
	uint32_t		depth = ( argc > 4 ) ? (uint32_t) std::atoi( argv[4] ) : 16;

	StreamSpec	s;
	s.channels = ch; s.bitDepth = depth; s.frameSize = 512;
	s.fullPackets = 6; s.tailFrames = 277;

	EncoderHarness h( s, 0 );
	h.EncodeAll();

	FILE * f = std::fopen( outPath, "wb" );
	if ( f == nullptr )
	{
		std::printf( "cannot open %s\n", outPath );
		return 2;
	}
	for ( uint32_t p = 0; p < s.NumPackets(); p++ )
	{
		uint32_t	len = (uint32_t) h.output[p].size();
		uint8_t	hdr[4] = { (uint8_t)( len >> 24 ), (uint8_t)( len >> 16 ),
		                          (uint8_t)( len >> 8 ), (uint8_t) len };
		std::fwrite( hdr, 1, 4, f );
		std::fwrite( h.output[p].data(), 1, len, f );
	}
	std::fclose( f );
	std::printf( "dumped %u serial packets (%uch/%u-bit) to %s\n", s.NumPackets(), ch, depth, outPath );
	return 0;
}

int main( int argc, char ** argv )
{
	if ( argc >= 2 && std::strcmp( argv[1], "--dump-serial" ) == 0 )
		return DumpSerial( argc, argv );

	std::printf( "ALAC parallel encoder offline tests\n" );

	const TestCase tests[] =
	{
		{ "signal correlation properties",		TestSignalProperties },
		{ "byte-identity matrix + PCM decode",	TestByteIdentityMatrix },
		{ "failure atomicity + retry (scripted)",	TestFailureAtomicityAndRetry },
		{ "threaded late failure + retry",		TestThreadedLateFailureRetry },
		{ "interleaved encoders / shared pool",		TestInterleavedEncoders },
	};

	for ( const TestCase & t : tests )
	{
		std::printf( "\n=== %s ===\n", t.name );
		int before = g_failures;
		t.fn();
		std::printf( "--- %s: %s (cumulative checks=%d failures=%d)\n",
			t.name, ( g_failures == before ? "PASS" : "FAIL" ), g_checks, g_failures );
	}

	std::printf( "\n========================================\n" );
	std::printf( "TOTAL checks=%d failures=%d -> %s\n",
		g_checks, g_failures, g_failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED" );
	return g_failures == 0 ? 0 : 1;
}
