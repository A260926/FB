// examples/wavefront.cpp
//
// Offline wavefront preview for TinyBVH's pausable WaveBatch kernel:
//   1. build a small triangle scene in memory (no external assets),
//   2. trace one Nearest WaveBatch for the whole W x H primary image
//      (input length is not limited by the fixed bundle width),
//   3. for every primary hit, trace a finite shadow ray (segment ending at
//      the point light) through a second Any WaveBatch,
//   4. write an ASCII P3 PPM (at least 32x32) to the single output path
//      given on the command line.
//
// Build/run through task_support/run.sh target; standalone:
//   c++ -std=c++17 -O1 -I. -include wavefront.h \
//       task_support/bvh_impl.cpp wavefront.cpp examples/wavefront.cpp -o wave_example
//   ./wave_example out.ppm

#include "wavefront.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace tinybvh;

namespace {

constexpr int W = 48;
constexpr int H = 48;

// Palette shared in spirit with tests/wavefront_target.cpp's PPM checks.
constexpr float BG_R = 42.f / 255.f, BG_G = 74.f / 255.f, BG_B = 138.f / 255.f;
constexpr float LIGHT_X = 7.0f, LIGHT_Y = 11.0f, LIGHT_Z = 10.0f;

struct Color { float r, g, b; };

struct Tri { bvhvec3 a, b, c; Color color; };

void AddTri( std::vector<bvhvec4>& verts, std::vector<Tri>& tris,
			 bvhvec3 a, bvhvec3 b, bvhvec3 c, Color col )
{
	verts.push_back( bvhvec4( a.x, a.y, a.z, 0.f ) );
	verts.push_back( bvhvec4( b.x, b.y, b.z, 0.f ) );
	verts.push_back( bvhvec4( c.x, c.y, c.z, 0.f ) );
	tris.push_back( { a, b, c, col } );
}

bvhvec3 NormalOf( const Tri& t )
{
	const bvhvec3 e1 = t.b - t.a;
	const bvhvec3 e2 = t.c - t.a;
	bvhvec3 n = tinybvh_cross( e1, e2 );
	const float l = sqrtf( n.x * n.x + n.y * n.y + n.z * n.z );
	return l > 1e-12f ? n * ( 1.0f / l ) : bvhvec3( 0.f, 1.f, 0.f );
}

int ToByte( float v )
{
	if ( v < 0.f ) v = 0.f;
	if ( v > 1.f ) v = 1.f;
	return (int)( v * 255.f + 0.5f );
}

} // namespace

int main( int argc, char** argv )
{
	if ( argc != 2 )
	{
		std::fprintf( stderr, "usage: %s <output.ppm>\n", argc > 0 ? argv[0] : "wavefront_example" );
		return 2;
	}
	const char* outPath = argv[1];

	// ---- in-program triangle scene -----------------------------------------
	std::vector<bvhvec4> verts;
	std::vector<Tri> tris;
	verts.reserve( 3 * 40 );
	tris.reserve( 40 );

	const Color sand{ 0.80f, 0.68f, 0.44f };
	const Color blockerCol{ 0.42f, 0.50f, 0.62f };	// cool blue-gray: dark shadow stays warm on the ground
	const Color boxA{ 0.25f, 0.55f, 0.62f };
	const Color boxB{ 0.70f, 0.55f, 0.20f };

	// Ground quad y=0, x in [-25,25], z in [-12,25]; winding faces +y.
	AddTri( verts, tris, bvhvec3( -25, 0, -12 ), bvhvec3( 25, 0, 25 ), bvhvec3( 25, 0, -12 ), sand );
	AddTri( verts, tris, bvhvec3( -25, 0, -12 ), bvhvec3( -25, 0, 25 ), bvhvec3( 25, 0, 25 ), sand );

	// Closed box helper (12 triangles).  The main blocker sits mid-scene and
	// casts a finite-ray shadow patch on the camera-side ground.
	auto addBox = [&]( float cx, float cz, float w, float d, float sy, Color col )
	{
		const float x0 = cx - w * 0.5f, x1 = cx + w * 0.5f;
		const float z0 = cz - d * 0.5f, z1 = cz + d * 0.5f;
		const float y0 = 0.f, y1 = sy;
		// bottom
		AddTri( verts, tris, bvhvec3( x0, y0, z0 ), bvhvec3( x1, y0, z1 ), bvhvec3( x1, y0, z0 ), col );
		AddTri( verts, tris, bvhvec3( x0, y0, z0 ), bvhvec3( x0, y0, z1 ), bvhvec3( x1, y0, z1 ), col );
		// top
		AddTri( verts, tris, bvhvec3( x0, y1, z0 ), bvhvec3( x1, y1, z0 ), bvhvec3( x1, y1, z1 ), col );
		AddTri( verts, tris, bvhvec3( x0, y1, z0 ), bvhvec3( x1, y1, z1 ), bvhvec3( x0, y1, z1 ), col );
		// -z face (toward camera)
		AddTri( verts, tris, bvhvec3( x0, y0, z0 ), bvhvec3( x1, y0, z0 ), bvhvec3( x1, y1, z0 ), col );
		AddTri( verts, tris, bvhvec3( x0, y0, z0 ), bvhvec3( x1, y1, z0 ), bvhvec3( x0, y1, z0 ), col );
		// +z face
		AddTri( verts, tris, bvhvec3( x0, y0, z1 ), bvhvec3( x1, y1, z1 ), bvhvec3( x1, y0, z1 ), col );
		AddTri( verts, tris, bvhvec3( x0, y0, z1 ), bvhvec3( x0, y1, z1 ), bvhvec3( x1, y1, z1 ), col );
		// -x face
		AddTri( verts, tris, bvhvec3( x0, y0, z0 ), bvhvec3( x0, y1, z0 ), bvhvec3( x0, y1, z1 ), col );
		AddTri( verts, tris, bvhvec3( x0, y0, z0 ), bvhvec3( x0, y1, z1 ), bvhvec3( x0, y0, z1 ), col );
		// +x face
		AddTri( verts, tris, bvhvec3( x1, y0, z0 ), bvhvec3( x1, y0, z1 ), bvhvec3( x1, y1, z1 ), col );
		AddTri( verts, tris, bvhvec3( x1, y0, z0 ), bvhvec3( x1, y1, z1 ), bvhvec3( x1, y1, z0 ), col );
	};
	addBox( 0.0f, 5.0f, 3.0f, 0.9f, 3.4f, blockerCol );	// main shadow caster
	addBox( -7.0f, 3.0f, 2.2f, 2.2f, 2.6f, boxA );
	addBox( 7.0f, 7.0f, 2.0f, 2.0f, 1.8f, boxB );

	BVH bvh;
	bvh.settings.useSIMDifavailable = false;	// deterministic object-split binary tree
	bvh.Build( verts.data(), (uint32_t)tris.size() );

	// ---- camera and primary wave batch -------------------------------------
	const bvhvec3 camPos( 0.f, 2.6f, -10.f );
	const bvhvec3 target( 0.f, 0.9f, 4.f );
	bvhvec3 fwd = target - camPos;
	{
		const float l = sqrtf( fwd.x * fwd.x + fwd.y * fwd.y + fwd.z * fwd.z );
		fwd = fwd * ( 1.0f / l );
	}
	const bvhvec3 worldUp( 0.f, 1.f, 0.f );
	bvhvec3 right = tinybvh_cross( worldUp, fwd );
	{
		const float l = sqrtf( right.x * right.x + right.y * right.y + right.z * right.z );
		right = right * ( 1.0f / l );
	}
	const bvhvec3 camUp = tinybvh_cross( fwd, right );
	const float tanHalf = tanf( 27.5f * 3.14159265f / 180.f );

	const size_t pixelCount = (size_t)W * H;
	std::vector<Ray> primaryRays;
	std::vector<WaveQuery> primaryQ( pixelCount, WaveQuery::Nearest );
	primaryRays.reserve( pixelCount );
	for ( int row = 0; row < H; ++row )
	{
		const float ny = 1.0f - ( row + 0.5f ) / H * 2.0f;	// row 0 is the top of the PPM
		for ( int col = 0; col < W; ++col )
		{
			const float nx = ( col + 0.5f ) / W * 2.0f - 1.0f;
			bvhvec3 d = fwd + right * ( nx * tanHalf ) + camUp * ( ny * tanHalf );
			// Deliberately unnormalized direction: TinyBVH's ray parameter is
			// along D, and the WaveBatch kernel must handle that convention.
			primaryRays.push_back( Ray( camPos, d, 60.0f ) );
		}
	}

	WaveBatch primary( bvh, primaryRays, primaryQ );
	while ( !primary.Done() ) primary.Step( 4096 );
	const WaveStats primaryStats = primary.Stats();
	const std::vector<WaveResult>& primaryResults = primary.Results();

	// ---- finite shadow rays for primary hits -------------------------------
	// One Any query per hit pixel; the shadow direction is the full vector to
	// the point light and hit.t = 1, so the segment is exactly [origin, L).
	std::vector<int> hitPixel;
	std::vector<Ray> shadowRays;
	std::vector<WaveQuery> shadowQ;
	hitPixel.reserve( pixelCount );
	shadowRays.reserve( pixelCount );
	shadowQ.reserve( pixelCount );
	for ( size_t i = 0; i < pixelCount; ++i )
	{
		if ( primaryResults[i].state != WaveState::Hit ) continue;
		const Ray& pr = primaryResults[i].ray;
		const Tri& tri = tris[pr.hit.prim];
		const bvhvec3 n = NormalOf( tri );
		const bvhvec3 p( pr.O.x + pr.D.x * pr.hit.t,
						  pr.O.y + pr.D.y * pr.hit.t,
						  pr.O.z + pr.D.z * pr.hit.t );
		const bvhvec3 origin = p + n * 0.02f;
		const bvhvec3 lightPos( LIGHT_X, LIGHT_Y, LIGHT_Z );
		const bvhvec3 sd = lightPos - origin;
		hitPixel.push_back( (int)i );
		shadowRays.push_back( Ray( origin, sd, 1.0f ) );
		shadowQ.push_back( WaveQuery::Any );
	}

	std::vector<bool> shadowed( hitPixel.size(), false );
	WaveStats shadowStats{};
	if ( !shadowRays.empty() )
	{
		WaveBatch shadow( bvh, shadowRays, shadowQ );
		while ( !shadow.Done() ) shadow.Step( 4096 );
		shadowStats = shadow.Stats();
		const std::vector<WaveResult>& sr = shadow.Results();
		for ( size_t i = 0; i < sr.size(); ++i )
			shadowed[i] = ( sr[i].state == WaveState::Hit && sr[i].occluded );
	}

	// ---- shade and write P3 PPM --------------------------------------------
	FILE* fp = std::fopen( outPath, "wb" );
	if ( fp == nullptr )
	{
		std::fprintf( stderr, "wavefront_example: cannot open %s for writing\n", outPath );
		return 3;
	}
	std::fprintf( fp, "P3\n%d %d\n255\n", W, H );

	int litGround = 0, shadowGround = 0, surface = 0;
	for ( int row = 0; row < H; ++row )
	{
		for ( int col = 0; col < W; ++col )
		{
			const size_t pi = (size_t)row * W + col;
			float r = BG_R, g = BG_G, b = BG_B;
			if ( primaryResults[pi].state == WaveState::Hit )
			{
				const Ray& pr = primaryResults[pi].ray;
				const Tri& tri = tris[pr.hit.prim];
				const bvhvec3 n = NormalOf( tri );
				const bvhvec3 p( pr.O.x + pr.D.x * pr.hit.t,
								  pr.O.y + pr.D.y * pr.hit.t,
								  pr.O.z + pr.D.z * pr.hit.t );
				bvhvec3 toLight( LIGHT_X - p.x, LIGHT_Y - p.y, LIGHT_Z - p.z );
				const float ll = sqrtf( toLight.x * toLight.x + toLight.y * toLight.y + toLight.z * toLight.z );
				toLight = toLight * ( ll > 1e-12f ? 1.0f / ll : 0.0f );
				float ndl = n.x * toLight.x + n.y * toLight.y + n.z * toLight.z;
				if ( ndl < 0.f ) ndl = 0.f;
				bool inShadow = false;
				for ( size_t k = 0; k < hitPixel.size(); ++k )
					if ( hitPixel[k] == (int)pi ) { inShadow = shadowed[k]; break; }
				// Ambient term plus a lambert term; shadowed pixels keep only
				// the dim ambient contribution (the finite shadow ray decided).
				const float shade = inShadow ? 0.24f : ( 0.34f + 0.66f * ndl );
				r = tri.color.r * shade;
				g = tri.color.g * shade;
				b = tri.color.b * shade;
				++surface;
				if ( tri.color.r > 0.7f && tri.color.g > 0.55f && tri.color.b < 0.5f )
				{
					if ( inShadow ) ++shadowGround; else ++litGround;
				}
			}
			std::fprintf( fp, "%d %d %d ", ToByte( r ), ToByte( g ), ToByte( b ) );
		}
		std::fputc( '\n', fp );
	}
	std::fclose( fp );

	std::printf( "WAVE_EXAMPLE ppm=%s size=%dx%d primaryHits=%zu surface=%d litGround=%d shadowGround=%d\n",
				 outPath, W, H, hitPixel.size(), surface, litGround, shadowGround );
	std::printf( "WAVE_EXAMPLE primaryStats nodeLoads=%llu boxTests=%llu triangleTests=%llu completed=%llu peakTasks=%llu\n",
				 (unsigned long long)primaryStats.nodeLoads, (unsigned long long)primaryStats.boxTests,
				 (unsigned long long)primaryStats.triangleTests, (unsigned long long)primaryStats.completed,
				 (unsigned long long)primaryStats.peakTasks );
	if ( !shadowRays.empty() )
		std::printf( "WAVE_EXAMPLE shadowStats rays=%zu occluded=%zu nodeLoads=%llu boxTests=%llu triangleTests=%llu\n",
					 shadowRays.size(),
					 (size_t)std::count( shadowed.begin(), shadowed.end(), true ),
					 (unsigned long long)shadowStats.nodeLoads, (unsigned long long)shadowStats.boxTests,
					 (unsigned long long)shadowStats.triangleTests );
	return 0;
}
