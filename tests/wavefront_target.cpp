// tests/wavefront_target.cpp
//
// Registered, check.h-driven tests for the pausable WaveBatch kernel
// (task_support/wave_contract.md).  Three groups:
//   masks   - lane masks spanning multiple 64-bit words, lengths, indexed /
//             stride geometry, signed-zero / non-unit directions, bundle wiring
//   resume  - budget-sequence invariance, fine accounting, mid-leaf append
//             of a lane hitting the earlier primitive, append after Done,
//             interleaved batches, atomic validation, example PPM content
//   opacity - transparent-before-opaque ordering, Any early-stop counts,
//             far-cluster box culling, randomized opacity micro maps
//
// The numerical oracle is an independent triangle-exhaustive enumeration
// (plus the production single-ray and bundle entry points).  This file does
// not define main: task_support/driver.c provides it.

#include "task_support/check.h"
#include "wavefront.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <glob.h>
#include <string>
#include <vector>

using namespace tinybvh;

namespace {

// ---------------------------------------------------------------------------
// deterministic random
// ---------------------------------------------------------------------------
struct Rng
{
	uint32_t s = 0x12345678u;
	Rng() = default;
	explicit Rng( uint32_t seed ) : s( seed ) {}
	uint32_t Next()
	{
		s ^= s << 13; s ^= s >> 17; s ^= s << 5;
		return s;
	}
	float Unit() { return (float)( Next() >> 8 ) * ( 1.0f / 16777216.0f ); }	// [0,1)
	float Range( float a, float b ) { return a + ( b - a ) * Unit(); }
};

// ---------------------------------------------------------------------------
// scene construction
// ---------------------------------------------------------------------------
void PushTri( std::vector<bvhvec4>& v, bvhvec3 a, bvhvec3 b, bvhvec3 c )
{
	v.push_back( bvhvec4( a.x, a.y, a.z, 0.0f ) );
	v.push_back( bvhvec4( b.x, b.y, b.z, 0.0f ) );
	v.push_back( bvhvec4( c.x, c.y, c.z, 0.0f ) );
}

// Tiled 5x5 grid of quads at z = 0 over [-6,6]^2; each quad is two triangles.
struct GridScene
{
	std::vector<bvhvec4> verts;
	uint32_t triCount = 0;
	static constexpr int RES = 5;
	static constexpr float SIZE = 12.0f;

	void Build()
	{
		verts.clear();
		triCount = 0;
		const float cell = SIZE / RES;
		for ( int j = 0; j < RES; ++j )
			for ( int i = 0; i < RES; ++i )
			{
				const float x0 = -SIZE * 0.5f + i * cell;
				const float y0 = -SIZE * 0.5f + j * cell;
				const float x1 = x0 + cell, y1 = y0 + cell;
				const bvhvec3 a( x0, y0, 0 ), b( x1, y0, 0 ), c( x1, y1, 0 ), d( x0, y1, 0 );
				PushTri( verts, a, b, c );	// tri 0 of the quad: a,b,c
				PushTri( verts, a, c, d );	// tri 1 of the quad: a,c,d
				triCount += 2;
			}
	}
	bvhvec3 CellInteriorPoint( int i, int j, float u, float v ) const
	{
		const float cell = SIZE / RES;
		const float x0 = -SIZE * 0.5f + i * cell;
		const float y0 = -SIZE * 0.5f + j * cell;
		// point = a + u*(b-a) + v*(c-a), inside tri (a,b,c) for u,v>=0,u+v<=1
		return bvhvec3( x0 + u * cell + v * cell, y0 + v * cell, 0.0f );
	}
};

// Force a root leaf holding exactly T distinct, spatially separated triangles
// in original prim order (the SAH builder declines to split when the
// traversal cost is dominant; this is a ordinary Build result).
BVH MakeRootLeafBVH( const std::vector<bvhvec4>& verts, uint32_t triCount )
{
	BVH b;
	b.settings.useSIMDifavailable = false;
	b.c_trav = 1.0e6f;
	b.c_int = 1.0f;
	b.Build( verts.data(), triCount );
	return b;
}

// The 3-triangle mid-leaf scene: prim0 around (-1.5,-1.6), prim1 around (1.5,-1.6),
// prim2 around (0,1.5), all near z=0.
std::vector<bvhvec4> MidLeafVerts()
{
	std::vector<bvhvec4> v;
	PushTri( v, bvhvec3( -2, -2, 0 ), bvhvec3( -1, -2, 0 ), bvhvec3( -1.5f, -1, 0 ) );
	PushTri( v, bvhvec3( 1, -2, 0.2f ), bvhvec3( 2, -2, 0.2f ), bvhvec3( 1.5f, -1, 0.2f ) );
	PushTri( v, bvhvec3( -0.5f, 1, 0 ), bvhvec3( 0.5f, 1, 0 ), bvhvec3( 0, 2, 0 ) );
	return v;
}

// ---------------------------------------------------------------------------
// independent exhaustive reference (own Moller-Trumbore; production opacity
// helpers are reused for the map convention)
// ---------------------------------------------------------------------------
struct BruteHit
{
	bool hit = false;
	float t = 0, u = 0, v = 0;
	uint32_t prim = 0;
};

bool BruteTri( const Ray& r, const bvhvec4& va, const bvhvec4& vb, const bvhvec4& vc,
			   float tmax, float& t, float& u, float& v )
{
	const bvhvec3 v0( va );
	const bvhvec3 e1 = bvhvec3( vb ) - v0;
	const bvhvec3 e2 = bvhvec3( vc ) - v0;
	const bvhvec3 h = tinybvh_cross( r.D, e2 );
	const float det = tinybvh_dot( e1, h );
	if ( det == 0.0f ) return false;
	const float inv = 1.0f / det;
	const bvhvec3 s = r.O - v0;
	u = inv * tinybvh_dot( s, h );
	const bvhvec3 q = tinybvh_cross( s, e1 );
	v = inv * tinybvh_dot( r.D, q );
	if ( !( u >= 0.0f && v >= 0.0f && u + v <= 1.0f ) ) return false;
	t = inv * tinybvh_dot( e2, q );
	if ( !( t >= 0.0f && t < tmax ) ) return false;
	return true;
}

void ResolveTri( const BVH& b, uint32_t pi, const bvhvec4*& a, const bvhvec4*& bb, const bvhvec4*& c )
{
	uint32_t i0, i1, i2;
	if ( b.vertIdx != nullptr )
	{
		i0 = b.vertIdx[pi * 3]; i1 = b.vertIdx[pi * 3 + 1]; i2 = b.vertIdx[pi * 3 + 2];
	}
	else { i0 = pi * 3; i1 = pi * 3 + 1; i2 = pi * 3 + 2; }
	a = &b.verts[i0]; bb = &b.verts[i1]; c = &b.verts[i2];
}

BruteHit BruteNearest( const BVH& b, const Ray& r )
{
	BruteHit best;
	float bound = r.hit.t;
	for ( uint32_t pi = 0; pi < b.triCount; ++pi )
	{
		const bvhvec4 *a, *bb, *c;
		ResolveTri( b, pi, a, bb, c );
		float t, u, v;
		if ( !BruteTri( r, *a, *bb, *c, bound, t, u, v ) ) continue;
		if ( b.opmap && !impl::tinybvh_opmap_opaque( b.opmap, b.opmapN, pi,
											   impl::tinybvh_opmap_index( u, v, b.opmapN ) ) )
			continue;
		bound = t;
		best.hit = true; best.t = t; best.u = u; best.v = v; best.prim = pi;
	}
	return best;
}

bool BruteOccluded( const BVH& b, const Ray& r )
{
	for ( uint32_t pi = 0; pi < b.triCount; ++pi )
	{
		const bvhvec4 *a, *bb, *c;
		ResolveTri( b, pi, a, bb, c );
		float t, u, v;
		if ( !BruteTri( r, *a, *bb, *c, r.hit.t, t, u, v ) ) continue;
		if ( b.opmap && !impl::tinybvh_opmap_opaque( b.opmap, b.opmapN, pi,
											   impl::tinybvh_opmap_index( u, v, b.opmapN ) ) )
			continue;
		return true;
	}
	return false;
}

// ---------------------------------------------------------------------------
// run harness
// ---------------------------------------------------------------------------
struct Run
{
	std::vector<WaveResult> res;
	WaveStats st;
};

// Run a fresh batch with the given per-Step budget cycle (empty => one huge
// budget).  Every schedule drives the same deterministic operation stream.
Run RunSchedule( const BVH& b, const std::vector<Ray>& rays, const std::vector<WaveQuery>& qs,
				 const std::vector<size_t>& budgets )
{
	WaveBatch batch( b, rays, qs );
	size_t idx = 0;
	unsigned guard = 0;
	while ( !batch.Done() && guard++ < 2000000u )
	{
		const size_t budget = budgets.empty() ? static_cast<size_t>( -1 ) : budgets[idx++ % budgets.size()];
		batch.Step( budget );
	}
	Run out;
	out.res = batch.Results();
	out.st = batch.Stats();
	return out;
}

Run RunBig( const BVH& b, const std::vector<Ray>& rays, const std::vector<WaveQuery>& qs )
{
	return RunSchedule( b, rays, qs, {} );
}

bool RayFieldsSame( const Ray& a, const Ray& b )
{
	return a.O.x == b.O.x && a.O.y == b.O.y && a.O.z == b.O.z &&
		   a.D.x == b.D.x && a.D.y == b.D.y && a.D.z == b.D.z &&
		   a.rD.x == b.rD.x && a.rD.y == b.rD.y && a.rD.z == b.rD.z &&
		   a.mask == b.mask && a.instIdx == b.instIdx &&
		   a.hit.t == b.hit.t && a.hit.u == b.hit.u && a.hit.v == b.hit.v &&
		   a.hit.prim == b.hit.prim && a.hit.inst == b.hit.inst;
}

int CompareRuns( const Run& a, const Run& b )
{
	TASK_CHECK( a.res.size() == b.res.size() );
	if ( a.res.size() != b.res.size() ) return 1;
	for ( size_t i = 0; i < a.res.size(); ++i )
	{
		const WaveResult& x = a.res[i];
		const WaveResult& y = b.res[i];
		TASK_CHECK( x.state == y.state );
		TASK_CHECK( x.occluded == y.occluded );
		TASK_CHECK( RayFieldsSame( x.ray, y.ray ) );
	}
	TASK_CHECK( a.st.nodeLoads == b.st.nodeLoads );
	TASK_CHECK( a.st.boxTests == b.st.boxTests );
	TASK_CHECK( a.st.triangleTests == b.st.triangleTests );
	TASK_CHECK( a.st.completed == b.st.completed );
	TASK_CHECK( a.st.peakTasks == b.st.peakTasks );
	return 0;
}

// Verify a completed run against the independent exhaustive reference and
// the preserved-input contract.
int CheckReference( const BVH& b, const std::vector<Ray>& rays,
					const std::vector<WaveQuery>& qs, const Run& run )
{
	TASK_CHECK( run.res.size() == rays.size() );
	for ( size_t i = 0; i < rays.size(); ++i )
	{
		const Ray& in = rays[i];
		const WaveResult& wr = run.res[i];
		// O/D/rD/mask/instIdx and non-hit fields are always preserved.
		TASK_CHECK( wr.ray.O.x == in.O.x && wr.ray.O.y == in.O.y && wr.ray.O.z == in.O.z );
		TASK_CHECK( wr.ray.D.x == in.D.x && wr.ray.D.y == in.D.y && wr.ray.D.z == in.D.z );
		TASK_CHECK( wr.ray.rD.x == in.rD.x && wr.ray.rD.y == in.rD.y && wr.ray.rD.z == in.rD.z );
		TASK_CHECK( wr.ray.mask == in.mask && wr.ray.instIdx == in.instIdx );
		if ( qs[i] == WaveQuery::Nearest )
		{
			const BruteHit bh = BruteNearest( b, in );
			TASK_CHECK( wr.state == ( bh.hit ? WaveState::Hit : WaveState::Miss ) );
			if ( bh.hit )
			{
				TASK_CHECK( wr.state == WaveState::Hit );
				TASK_CHECK( std::fabs( wr.ray.hit.t - bh.t ) < 2e-4f );
				TASK_CHECK( wr.ray.hit.prim == bh.prim );
				TASK_CHECK( std::fabs( wr.ray.hit.u - bh.u ) < 2e-4f );
				TASK_CHECK( std::fabs( wr.ray.hit.v - bh.v ) < 2e-4f );
			}
			else
			{
				TASK_CHECK( wr.ray.hit.t == in.hit.t );
				TASK_CHECK( wr.ray.hit.u == in.hit.u && wr.ray.hit.v == in.hit.v );
				TASK_CHECK( wr.ray.hit.prim == in.hit.prim && wr.ray.hit.inst == in.hit.inst );
			}
		}
		else
		{
			const bool occ = BruteOccluded( b, in );
			TASK_CHECK( wr.state == ( occ ? WaveState::Hit : WaveState::Miss ) );
			TASK_CHECK( wr.occluded == occ );
			// Any result keeps the input ray field-for-field.
			TASK_CHECK( wr.ray.hit.t == in.hit.t && wr.ray.hit.u == in.hit.u && wr.ray.hit.v == in.hit.v );
			TASK_CHECK( wr.ray.hit.prim == in.hit.prim && wr.ray.hit.inst == in.hit.inst );
		}
	}
	return 0;
}

// Cross-check a run against the production single-ray entries.
int CheckProductionOracle( const BVH& b, const std::vector<Ray>& rays,
						   const std::vector<WaveQuery>& qs, const Run& run )
{
	for ( size_t i = 0; i < rays.size(); ++i )
	{
		const WaveResult& wr = run.res[i];
		if ( qs[i] == WaveQuery::Nearest )
		{
			Ray pr = rays[i];
			b.Intersect( pr );
			// A registered production hit strictly tightens the half-open bound;
			// a miss leaves the caller's hit.t (and prim) untouched.
			const bool prodHit = pr.hit.t < rays[i].hit.t;
			if ( prodHit )
			{
				TASK_CHECK( wr.state == WaveState::Hit );
				TASK_CHECK( wr.ray.hit.prim == pr.hit.prim );
				TASK_CHECK( std::fabs( wr.ray.hit.t - pr.hit.t ) < 1e-5f );
			}
			else
			{
				TASK_CHECK( wr.state == WaveState::Miss );
				TASK_CHECK( wr.ray.hit.t == rays[i].hit.t );
			}
		}
		else
		{
			Ray oray = rays[i];
			const bool occ = b.IsOccluded( oray );
			TASK_CHECK( wr.state == ( occ ? WaveState::Hit : WaveState::Miss ) );
			TASK_CHECK( wr.occluded == occ );
		}
	}
	return 0;
}

int BudgetInvariance( const BVH& b, const std::vector<Ray>& rays, const std::vector<WaveQuery>& qs )
{
	const Run r1 = RunSchedule( b, rays, qs, { 1 } );
	const Run r7 = RunSchedule( b, rays, qs, { 7 } );
	const Run rmix = RunSchedule( b, rays, qs, { 1, 7, 3, 13, 5 } );
	const Run rbig = RunBig( b, rays, qs );
	TASK_CHECK( CompareRuns( r1, rbig ) == 0 );
	TASK_CHECK( CompareRuns( r7, rbig ) == 0 );
	TASK_CHECK( CompareRuns( rmix, rbig ) == 0 );
	TASK_CHECK( CheckReference( b, rays, qs, rbig ) == 0 );
	TASK_CHECK( CheckProductionOracle( b, rays, qs, rbig ) == 0 );
	return 0;
}

bool ThrowsInvalid( const std::function<void()>& fn )
{
	try { fn(); }
	catch ( const std::invalid_argument& ) { return true; }
	catch ( ... ) { return false; }
	return false;
}

// ---------------------------------------------------------------------------
// PPM content check for examples/wavefront.cpp output
// ---------------------------------------------------------------------------
std::string FindExamplePpm()
{
	if ( const char* env = std::getenv( "WAVE_EXAMPLE_PPM" ) )
		if ( *env ) return std::string( env );
#ifdef TINYBVH_NO_SIMD
	const char* pattern = ".task-build/wave.*/example-scalar.ppm";
#else
	const char* pattern = ".task-build/wave.*/example-native.ppm";
#endif
	glob_t g;
	std::string path;
	if ( glob( pattern, 0, nullptr, &g ) == 0 && g.gl_pathc > 0 )
		path = g.gl_pathv[g.gl_pathc - 1];
	globfree( &g );
	return path;
}

int CheckExamplePpmContent()
{
	const std::string path = FindExamplePpm();
	TASK_CHECK( !path.empty() );
	if ( path.empty() ) return 1;
	std::ifstream f( path );
	TASK_CHECK( (bool)f );
	if ( !f ) return 1;
	std::string magic; int w = 0, h = 0, maxv = 0;
	f >> magic >> w >> h >> maxv;
	TASK_CHECK( magic == "P3" );
	TASK_CHECK( w >= 32 && h >= 32 );
	TASK_CHECK( maxv == 255 );
	std::vector<int> px;
	px.resize( (size_t)w * h * 3 );
	for ( size_t i = 0; i < px.size(); ++i )
	{
		TASK_CHECK( (bool)( f >> px[i] ) );
		TASK_CHECK( px[i] >= 0 && px[i] <= 255 );
	}
	int extra = 0;
	if ( f >> extra ) TASK_CHECK( false );	// no trailing tokens

	auto distBg = [&]( int r, int g, int b )
	{
		const int dr = r - 42, dg = g - 74, db = b - 138;
		return std::sqrt( (float)( dr * dr + dg * dg + db * db ) );
	};
	auto lum = []( int r, int g, int b ) { return 0.299f * r + 0.587f * g + 0.114f * b; };
	long surface = 0, warmLit = 0, warmShadow = 0;
	double litLumSum = 0, shadowLumSum = 0;
	for ( int y = 0; y < h; ++y )
		for ( int x = 0; x < w; ++x )
		{
			const int r = px[( (size_t)y * w + x ) * 3 + 0];
			const int g = px[( (size_t)y * w + x ) * 3 + 1];
			const int b = px[( (size_t)y * w + x ) * 3 + 2];
			if ( distBg( r, g, b ) < 35.0f ) continue;
			++surface;
			const float L = lum( r, g, b );
			// Bright warm sand (lit ground).
			if ( r > 140 && g > 110 && b < 150 && r > b + 25 && L > 120.0f )
			{
				++warmLit; litLumSum += L;
			}
			// Dark warm sand (shadowed ground: sandy hue retained, low value).
			if ( r > b + 8 && g > b + 4 && r < 120 && L < 85.0f )
			{
				++warmShadow; shadowLumSum += L;
			}
		}
	const long total = (long)w * h;
	TASK_CHECK( surface > total / 5 );				// real non-background content
	TASK_CHECK( warmLit >= 50 );					// lit ground present
	TASK_CHECK( warmShadow >= 20 );					// shadowed ground patch present
	if ( warmLit && warmShadow )
	{
		const double litMean = litLumSum / warmLit;
		const double shadowMean = shadowLumSum / warmShadow;
		TASK_CHECK( litMean - shadowMean > 40.0 );	// shadow relationship, not just a file
	}
	std::printf( "  ppm=%s %dx%d surface=%ld warmLit=%ld warmShadow=%ld\n",
				 path.c_str(), w, h, surface, warmLit, warmShadow );
	return 0;
}

// ---------------------------------------------------------------------------
// Group masks
// ---------------------------------------------------------------------------
int CaseMasksWideDivergent()
{
	GridScene grid; grid.Build();
	BVH b;
	b.settings.useSIMDifavailable = false;
	b.Build( grid.verts.data(), grid.triCount );

	std::vector<Ray> rays;
	std::vector<WaveQuery> qs;
	Rng rng;
	// 140 targeted rays into known interior points of grid tri (a,b,c).
	for ( int i = 0; i < 140; ++i )
	{
		const int cell = i % ( GridScene::RES * GridScene::RES );
		const int ci = cell % GridScene::RES, cj = cell / GridScene::RES;
		const float u = 0.22f + 0.06f * ( i % 3 );
		const float v = 0.22f + 0.06f * ( ( i / 3 ) % 3 );
		const bvhvec3 p = grid.CellInteriorPoint( ci, cj, u, v );
		const float dz = 1.0f + 0.37f * ( i % 5 );	// non-unit z direction scale
		rays.push_back( Ray( bvhvec3( p.x, p.y, -8.0f ), bvhvec3( 0.0f, 0.0f, dz ), 100.0f ) );
		qs.push_back( ( i & 1 ) ? WaveQuery::Any : WaveQuery::Nearest );
	}
	// 40 generic divergent oblique rays (span the third 64-bit lane word too:
	// total 180 > 128).
	for ( int i = 0; i < 40; ++i )
	{
		const float ox = rng.Range( -7.0f, 7.0f ), oy = rng.Range( -7.0f, 7.0f );
		const float dx = rng.Range( -1.6f, 1.6f ), dy = rng.Range( -1.6f, 1.6f );
		const float dz = rng.Range( 1.2f, 2.6f );
		Ray r( bvhvec3( ox, oy, -8.0f ), bvhvec3( dx, dy, dz ), 100.0f );
		rays.push_back( r );
		qs.push_back( ( i & 1 ) ? WaveQuery::Nearest : WaveQuery::Any );
	}
	TASK_CHECK( rays.size() == 180 );
	return BudgetInvariance( b, rays, qs );
}

int CaseMasksIdenticalMerge()
{
	GridScene grid; grid.Build();
	BVH b;
	b.settings.useSIMDifavailable = false;
	b.Build( grid.verts.data(), grid.triCount );

	const Ray one( bvhvec3( 0.3f, 0.2f, -8.0f ), bvhvec3( 0.0f, 0.0f, 2.0f ), 100.0f );
	std::vector<Ray> many( 129, one );
	std::vector<WaveQuery> qn( 129, WaveQuery::Nearest );
	std::vector<WaveQuery> qa( 129, WaveQuery::Any );
	std::vector<Ray> single( 1, one );
	std::vector<WaveQuery> q1n( 1, WaveQuery::Nearest );
	std::vector<WaveQuery> q1a( 1, WaveQuery::Any );

	const Run bigN = RunBig( b, many, qn );
	const Run oneN = RunBig( b, single, q1n );
	const Run bigA = RunBig( b, many, qa );
	const Run oneA = RunBig( b, single, q1a );

	TASK_CHECK( bigN.res.size() == 129 );
	TASK_CHECK( bigN.st.nodeLoads == oneN.st.nodeLoads );	// shared node reads merge
	TASK_CHECK( bigN.st.boxTests == 129 * oneN.st.boxTests );
	TASK_CHECK( bigN.st.triangleTests == 129 * oneN.st.triangleTests );
	TASK_CHECK( bigN.st.peakTasks == oneN.st.peakTasks );
	TASK_CHECK( bigA.st.nodeLoads == oneA.st.nodeLoads );
	TASK_CHECK( bigA.st.boxTests == 129 * oneA.st.boxTests );
	TASK_CHECK( bigA.st.triangleTests == 129 * oneA.st.triangleTests );
	TASK_CHECK( bigN.st.completed == 129 && bigA.st.completed == 129 );
	for ( size_t i = 0; i < 129; ++i )
	{
		TASK_CHECK( bigN.res[i].state == oneN.res[0].state );
		TASK_CHECK( bigN.res[i].ray.hit.prim == oneN.res[0].ray.hit.prim );
		TASK_CHECK( std::fabs( bigN.res[i].ray.hit.t - oneN.res[0].ray.hit.t ) < 1e-6f );
		TASK_CHECK( bigA.res[i].occluded == oneA.res[0].occluded );
	}
	TASK_CHECK( CheckReference( b, many, qn, bigN ) == 0 );
	return 0;
}

int CaseMasksLengthsIndexedStride()
{
	// --- arbitrary lengths including 0 and bundle-width boundaries ----------
	const std::vector<bvhvec4> mv = MidLeafVerts();
	BVH leaf = MakeRootLeafBVH( mv, 3 );
	Rng rng;
	for ( int len : { 0, 1, 2, 63, 64, 65, 100 } )
	{
		std::vector<Ray> rays;
		std::vector<WaveQuery> qs;
		for ( int i = 0; i < len; ++i )
		{
			const float ox = rng.Range( -2.5f, 2.5f ), oy = rng.Range( -2.5f, 2.5f );
			rays.push_back( Ray( bvhvec3( ox, oy, -5.0f ),
								 bvhvec3( rng.Range( -0.4f, 0.4f ), rng.Range( -0.4f, 0.4f ), rng.Range( 1.0f, 2.0f ) ),
								 20.0f ) );
			qs.push_back( ( i & 1 ) ? WaveQuery::Any : WaveQuery::Nearest );
		}
		if ( len == 0 )
		{
			WaveBatch empty( leaf, rays, qs );
			TASK_CHECK( empty.Done() );
			TASK_CHECK( empty.Results().empty() );
			TASK_CHECK( empty.Step( 1 ) == 0 );
			const WaveStats s0 = empty.Stats();
			TASK_CHECK( s0.nodeLoads == 0 && s0.boxTests == 0 && s0.triangleTests == 0 && s0.completed == 0 );
			continue;
		}
		const Run r1 = RunSchedule( leaf, rays, qs, { 1 } );
		const Run rb = RunBig( leaf, rays, qs );
		TASK_CHECK( CompareRuns( r1, rb ) == 0 );
		TASK_CHECK( CheckReference( leaf, rays, qs, rb ) == 0 );
	}

	// --- indexed shared-vertex grid ------------------------------------------
	const int res = 4;
	std::vector<bvhvec4> iv;
	std::vector<uint32_t> idx;
	for ( int j = 0; j <= res; ++j )
		for ( int i = 0; i <= res; ++i )
			iv.push_back( bvhvec4( 10.0f * i / res - 5.0f, 10.0f * j / res - 5.0f, 0.0f, 0.0f ) );
	for ( int j = 0; j < res; ++j )
		for ( int i = 0; i < res; ++i )
		{
			const uint32_t a = j * ( res + 1 ) + i, b = a + 1, c = a + res + 1, d = c + 1;
			const uint32_t tri[6] = { a, b, c, b, d, c };
			for ( uint32_t t : tri ) idx.push_back( t );
		}
	BVH ib;
	ib.settings.useSIMDifavailable = false;
	ib.Build( iv.data(), idx.data(), (uint32_t)( idx.size() / 3 ) );
	TASK_CHECK( ib.isIndexed() );
	{
		std::vector<Ray> rays; std::vector<WaveQuery> qs;
		for ( int i = 0; i < 24; ++i )
		{
			const float x = -4.5f + ( i % 6 ) * 1.8f;
			const float y = -4.5f + ( ( i / 6 ) % 4 ) * 3.0f;
			rays.push_back( Ray( bvhvec3( x, y, -6.0f ), bvhvec3( 0, 0, 2 ), 30 ) );
			qs.push_back( ( i & 1 ) ? WaveQuery::Any : WaveQuery::Nearest );
		}
		const Run r1 = RunSchedule( ib, rays, qs, { 1 } );
		const Run rb = RunBig( ib, rays, qs );
		TASK_CHECK( CompareRuns( r1, rb ) == 0 );
		TASK_CHECK( CheckReference( ib, rays, qs, rb ) == 0 );
		TASK_CHECK( CheckProductionOracle( ib, rays, qs, rb ) == 0 );
	}

	// --- sliced / stride geometry (32-byte records, vertex at offset 0) ------
	struct SVert { bvhvec4 p; float pad[4]; };
	static_assert( sizeof( SVert ) == 32, "stride record size" );
	const std::vector<bvhvec4> src = MidLeafVerts();
	std::vector<SVert> sv( src.size() );
	for ( size_t i = 0; i < src.size(); ++i ) { sv[i].p = src[i]; for ( int k = 0; k < 4; ++k ) sv[i].pad[k] = 0.0f; }
	bvhvec4slice slice( reinterpret_cast<const bvhvec4*>( sv.data() ), (uint32_t)src.size(), (uint32_t)sizeof( SVert ) );
	BVH sb;
	sb.settings.useSIMDifavailable = false;
	sb.Build( slice );	// non-indexed sliced build: primCount = slice.count / 3
	{
		std::vector<Ray> rays; std::vector<WaveQuery> qs;
		const float ox[3] = { -1.5f, 1.5f, 0.0f };
		const float oy[3] = { -1.6f, -1.6f, 1.5f };
		for ( int i = 0; i < 12; ++i )
		{
			const int k = i % 3;
			rays.push_back( Ray( bvhvec3( ox[k] + 0.05f * ( i / 3 ), oy[k], -5.0f ),
								 bvhvec3( 0.0f, 0.0f, 2.0f ), 20.0f ) );
			qs.push_back( WaveQuery::Nearest );
		}
		const Run rb = RunBig( sb, rays, qs );
		TASK_CHECK( CheckReference( sb, rays, qs, rb ) == 0 );
		TASK_CHECK( CheckProductionOracle( sb, rays, qs, rb ) == 0 );
	}
	return 0;
}

int CaseMasksAxisZeroNonUnit()
{
	const std::vector<bvhvec4> mv = MidLeafVerts();
	BVH b = MakeRootLeafBVH( mv, 3 );
	std::vector<Ray> rays;
	std::vector<WaveQuery> qs;
	// Positive and negative zero axial components, non-unit directions, and
	// origins on / near the leaf bounds.
	const float nz = -0.0f;
	rays.push_back( Ray( bvhvec3( -1.5f, -1.6f, -5.0f ), bvhvec3( 0.0f, 0.0f, 2.0f ), 10.0f ) );
	rays.push_back( Ray( bvhvec3( -1.5f, -1.6f, -5.0f ), bvhvec3( nz, 0.0f, 2.0f ), 10.0f ) );
	rays.push_back( Ray( bvhvec3( -1.5f, -1.6f, -5.0f ), bvhvec3( 0.0f, nz, 2.0f ), 10.0f ) );
	rays.push_back( Ray( bvhvec3( 1.5f, -1.6f, -5.0f ), bvhvec3( 0.0f, 0.0f, 4.0f ), 10.0f ) );	// non-unit z
	rays.push_back( Ray( bvhvec3( 0.0f, 1.5f, -5.0f ), bvhvec3( 0.0f, 0.0f, 1.0f ), 10.0f ) );
	rays.push_back( Ray( bvhvec3( -3.0f, -2.0f, 0.0f ), bvhvec3( 1.0f, 0.0f, 0.0f ), 10.0f ) );	// along +x at z=0 plane
	rays.push_back( Ray( bvhvec3( 3.0f, -2.0f, 0.2f ), bvhvec3( -1.0f, 0.0f, 0.0f ), 10.0f ) );	// along -x at prim1 z
	rays.push_back( Ray( bvhvec3( 0.0f, -4.0f, -5.0f ), bvhvec3( 0.3f, 0.2f, 1.0f ), 30.0f ) );	// oblique non-unit
	for ( size_t i = 0; i < rays.size(); ++i ) qs.push_back( ( i & 1 ) ? WaveQuery::Any : WaveQuery::Nearest );
	const Run r1 = RunSchedule( b, rays, qs, { 1 } );
	const Run rb = RunBig( b, rays, qs );
	TASK_CHECK( CompareRuns( r1, rb ) == 0 );
	TASK_CHECK( CheckReference( b, rays, qs, rb ) == 0 );
	TASK_CHECK( CheckProductionOracle( b, rays, qs, rb ) == 0 );
	// Explicit signed-zero rD convention must match the library's own rcp.
	Ray sz( bvhvec3( 0, 0, 0 ), bvhvec3( nz, 0, 1 ), 10 );
	TASK_CHECK( sz.rD.x < 0.0f );	// safercp(-0) keeps the sign via copysign
	return 0;
}

int CaseMasksBundleDispatch()
{
	GridScene grid; grid.Build();
	BVH b;
	b.settings.useSIMDifavailable = false;
	b.Build( grid.verts.data(), grid.triCount );
	TASK_CHECK( tinybvh::wave_bridge::bundleNearestFloat != nullptr );
	TASK_CHECK( tinybvh::wave_bridge::bundleOccludedFloat != nullptr );

	constexpr uint32_t N = TINYBVH_BUNDLE_RAYS;	// fixed bundle length macro
	std::vector<Ray> rays;
	Rng rng;
	for ( uint32_t i = 0; i < N; ++i )
	{
		const float x = rng.Range( -5.5f, 5.5f ), y = rng.Range( -5.5f, 5.5f );
		rays.push_back( Ray( bvhvec3( x, y, -8.0f ),
							 bvhvec3( rng.Range( -0.3f, 0.3f ), rng.Range( -0.3f, 0.3f ), rng.Range( 1.5f, 2.5f ) ),
							 60.0f ) );
	}
	std::vector<Ray> refRays = rays;
	std::vector<WaveQuery> qn( N, WaveQuery::Nearest ), qa( N, WaveQuery::Any );
	const Run waveN = RunBig( b, refRays, qn );
	const Run waveA = RunBig( b, refRays, qa );

	// Plain float BVH bundle now dispatches through the wave kernel.
	std::vector<Ray> bundleRays = rays;
	b.IntersectBundle( bundleRays.data() );
	for ( uint32_t i = 0; i < N; ++i )
	{
		TASK_CHECK( bundleRays[i].hit.prim == waveN.res[i].ray.hit.prim );
		TASK_CHECK( std::fabs( bundleRays[i].hit.t - waveN.res[i].ray.hit.t ) < 1e-5f );
		Ray prod = rays[i];
		b.Intersect( prod );
		if ( prod.hit.t < rays[i].hit.t )
		{
			TASK_CHECK( bundleRays[i].hit.prim == prod.hit.prim );
			TASK_CHECK( std::fabs( bundleRays[i].hit.t - prod.hit.t ) < 1e-5f );
		}
	}
	std::array<bool, TINYBVH_BUNDLE_RAYS> occ{};
	std::vector<Ray> occRays = rays;
	b.IsOccludedBundle( occRays.data(), occ.data() );
	for ( uint32_t i = 0; i < N; ++i )
	{
		TASK_CHECK( occ[i] == waveA.res[i].occluded );
		Ray prod = rays[i];
		TASK_CHECK( occ[i] == b.IsOccluded( prod ) );
	}

	// BVH4_CPU scalar/native bundle fallback routes through its held binary BVH.
	BVH4_CPU b4;
	b4.settings.useSIMDifavailable = false;
	b4.Build( grid.verts.data(), grid.triCount );
	TASK_CHECK( b4.bvh4.bvh.bvhNode != nullptr && b4.bvh4.bvh.triCount == grid.triCount );
	std::vector<Ray> b4Rays = rays;
	b4.IntersectBundle( b4Rays.data() );
	for ( uint32_t i = 0; i < N; ++i )
	{
		TASK_CHECK( b4Rays[i].hit.prim == waveN.res[i].ray.hit.prim );
		TASK_CHECK( std::fabs( b4Rays[i].hit.t - waveN.res[i].ray.hit.t ) < 1e-4f );
	}
	std::array<bool, TINYBVH_BUNDLE_RAYS> b4occ{};
	std::vector<Ray> b4occRays = rays;
	b4.IsOccludedBundle( b4occRays.data(), b4occ.data() );
	for ( uint32_t i = 0; i < N; ++i )
		TASK_CHECK( b4occ[i] == waveA.res[i].occluded );
	return 0;
}

// ---------------------------------------------------------------------------
// Group resume
// ---------------------------------------------------------------------------
int CaseResumeBudgetInvariance()
{
	GridScene grid; grid.Build();
	BVH b;
	b.settings.useSIMDifavailable = false;
	b.Build( grid.verts.data(), grid.triCount );
	std::vector<Ray> rays;
	std::vector<WaveQuery> qs;
	Rng rng;
	for ( int i = 0; i < 48; ++i )
	{
		rays.push_back( Ray( bvhvec3( rng.Range( -6.5f, 6.5f ), rng.Range( -6.5f, 6.5f ), -8.0f ),
							 bvhvec3( rng.Range( -0.8f, 0.8f ), rng.Range( -0.8f, 0.8f ), rng.Range( 1.2f, 2.4f ) ),
							 80.0f ) );
		qs.push_back( ( i % 3 == 0 ) ? WaveQuery::Any : WaveQuery::Nearest );
	}
	return BudgetInvariance( b, rays, qs );
}

int CaseResumeStepAccounting()
{
	const std::vector<bvhvec4> mv = MidLeafVerts();
	BVH b = MakeRootLeafBVH( mv, 3 );
	std::vector<Ray> rays;
	std::vector<WaveQuery> qs;
	for ( int i = 0; i < 6; ++i )
		rays.push_back( Ray( bvhvec3( -1.5f + 0.1f * i, -1.6f, -5.0f ), bvhvec3( 0, 0, 2 ), 20 ) );
	for ( int i = 0; i < 6; ++i ) qs.push_back( WaveQuery::Nearest );

	WaveBatch batch( b, rays, qs );
	const WaveStats initial = batch.Stats();
	TASK_CHECK( initial.nodeLoads == 0 && initial.boxTests == 0 && initial.triangleTests == 0 );
	TASK_CHECK( batch.Step( 0 ) == 0 );
	TASK_CHECK( batch.Stats().nodeLoads == 0 );
	TASK_CHECK( batch.Step( 1 ) == 1 );	// first op is the root node load
	uint64_t work = 1;
	unsigned steps = 0;
	while ( !batch.Done() && steps++ < 200000u )
	{
		const size_t n = batch.Step( 1 );
		TASK_CHECK( n <= 1 );
		work += (uint64_t)n;
	}
	TASK_CHECK( batch.Done() );
	const WaveStats st = batch.Stats();
	TASK_CHECK( work == st.nodeLoads + st.boxTests + st.triangleTests );
	TASK_CHECK( st.nodeLoads == 1 );		// root leaf cached once
	TASK_CHECK( st.triangleTests == 6 * 3 );
	// Budget 0 after completion changes nothing.
	const WaveStats before = batch.Stats();
	TASK_CHECK( batch.Step( 12345 ) == 0 );
	const WaveStats after = batch.Stats();
	TASK_CHECK( before.nodeLoads == after.nodeLoads && before.boxTests == after.boxTests &&
				before.triangleTests == after.triangleTests && before.completed == after.completed &&
				before.peakTasks == after.peakTasks );
	return 0;
}

int CaseResumeMidLeafAppend()
{
	const std::vector<bvhvec4> mv = MidLeafVerts();
	BVH b = MakeRootLeafBVH( mv, 3 );
	TASK_CHECK( b.bvhNode[0].isLeaf() && b.bvhNode[0].triCount == 3 );
	TASK_CHECK( b.primIdx[0] == 0 && b.primIdx[1] == 1 && b.primIdx[2] == 2 );

	// Old lane targets the LAST prim (prim2) and runs Nearest; its leaf cursor
	// will first test prim0 (the early primitive the late lane must redo).
	const Ray oldRay( bvhvec3( 0.0f, 1.5f, -5.0f ), bvhvec3( 0.0f, 0.0f, 2.0f ), 10.0f );
	// New lane hits ONLY prim0 (the leaf's first primitive).
	const Ray newRay( bvhvec3( -1.5f, -1.6f, -5.0f ), bvhvec3( 0.0f, 0.0f, 2.0f ), 10.0f );
	{
		const BruteHit bo = BruteNearest( b, oldRay );
		const BruteHit bn = BruteNearest( b, newRay );
		TASK_CHECK( bo.hit && bo.prim == 2 );
		TASK_CHECK( bn.hit && bn.prim == 0 );
	}

	std::vector<Ray> oldRays{ oldRay };
	std::vector<WaveQuery> oldQ{ WaveQuery::Nearest };
	WaveBatch batch( b, oldRays, oldQ );

	TASK_CHECK( batch.Step( 1 ) == 1 );	// root node load
	TASK_CHECK( batch.Stats().nodeLoads == 1 );
	TASK_CHECK( batch.Step( 1 ) == 1 );	// old lane tests leaf prim0
	const WaveStats pause = batch.Stats();
	TASK_CHECK( pause.triangleTests == 1 && pause.boxTests == 0 );
	TASK_CHECK( !batch.Done() );

	std::vector<Ray> newRays{ newRay };
	std::vector<WaveQuery> newQ{ WaveQuery::Nearest };
	const size_t firstIndex = batch.Append( newRays, newQ );
	TASK_CHECK( firstIndex == 1 );
	const WaveStats afterAppend = batch.Stats();
	TASK_CHECK( afterAppend.nodeLoads == pause.nodeLoads &&
				afterAppend.boxTests == pause.boxTests &&
				afterAppend.triangleTests == pause.triangleTests );	// Append does no work
	TASK_CHECK( !batch.Done() );
	TASK_CHECK( batch.Results().size() == 2 );

	// Finish with budget-1 micro steps (resume from the saved cursors).
	unsigned guard = 0;
	while ( !batch.Done() && guard++ < 200000u ) batch.Step( 1 );
	TASK_CHECK( batch.Done() );
	const WaveStats st = batch.Stats();
	const auto& res = batch.Results();
	TASK_CHECK( res.size() == 2 );
	TASK_CHECK( res[0].state == WaveState::Hit && res[0].ray.hit.prim == 2 );
	TASK_CHECK( std::fabs( res[0].ray.hit.t - 2.5f ) < 1e-5f );
	TASK_CHECK( res[1].state == WaveState::Hit && res[1].ray.hit.prim == 0 );
	TASK_CHECK( std::fabs( res[1].ray.hit.t - 2.5f ) < 1e-5f );
	// Old cohort: 3 prim tests once; late cohort re-walks all 3 (including
	// the earlier prim0): 6 triangle tests total, no repeated old tests.
	TASK_CHECK( st.nodeLoads == 1 && st.boxTests == 0 && st.triangleTests == 6 );
	TASK_CHECK( st.completed == 2 && st.peakTasks == 1 );

	// Same event sequence as a from-start batch must give identical results and
	// counts (the online cohort split adds no work).
	std::vector<Ray> both{ oldRay, newRay };
	std::vector<WaveQuery> bothQ{ WaveQuery::Nearest, WaveQuery::Nearest };
	const Run control = RunBig( b, both, bothQ );
	TASK_CHECK( CompareRuns( Run{ batch.Results(), batch.Stats() }, control ) == 0 );
	TASK_CHECK( CheckReference( b, both, bothQ, control ) == 0 );
	return 0;
}

int CaseResumeAppendAfterDone()
{
	GridScene grid; grid.Build();
	BVH b;
	b.settings.useSIMDifavailable = false;
	b.Build( grid.verts.data(), grid.triCount );
	std::vector<Ray> rays;
	std::vector<WaveQuery> qs;
	for ( int i = 0; i < 5; ++i )
		rays.push_back( Ray( bvhvec3( 0.3f + 0.2f * i, 0.2f, -8.0f ), bvhvec3( 0, 0, 2 ), 60 ) );
	for ( int i = 0; i < 5; ++i ) qs.push_back( WaveQuery::Nearest );

	WaveBatch batch( b, rays, qs );
	while ( !batch.Done() ) batch.Step( 17 );
	TASK_CHECK( batch.Done() );
	const WaveStats doneStats = batch.Stats();
	const size_t oldSize = batch.Results().size();
	TASK_CHECK( oldSize == 5 && doneStats.completed == 5 );

	// Append duplicates of existing rays after completion: root work restarts,
	// but every node metadata is reused from the session cache.
	std::vector<Ray> more{ rays[0], rays[1], rays[2] };
	std::vector<WaveQuery> moreQ{ WaveQuery::Nearest, WaveQuery::Any, WaveQuery::Nearest };
	const size_t first = batch.Append( more, moreQ );
	TASK_CHECK( first == 5 );
	TASK_CHECK( !batch.Done() );
	TASK_CHECK( batch.Stats().nodeLoads == doneStats.nodeLoads );
	while ( !batch.Done() ) batch.Step( 1 );
	TASK_CHECK( batch.Done() );
	const WaveStats st2 = batch.Stats();
	TASK_CHECK( batch.Results().size() == 8 );
	TASK_CHECK( st2.completed == 8 );
	TASK_CHECK( st2.nodeLoads == doneStats.nodeLoads );	// no node reloaded
	TASK_CHECK( st2.boxTests > doneStats.boxTests );		// new lane work counted
	TASK_CHECK( st2.triangleTests > doneStats.triangleTests );
	TASK_CHECK( batch.Results()[5].state == WaveState::Hit );
	TASK_CHECK( batch.Results()[5].ray.hit.prim == batch.Results()[0].ray.hit.prim );
	TASK_CHECK( batch.Results()[6].occluded == true );

	// Empty append returns the current length and changes nothing.
	const WaveStats beforeEmpty = batch.Stats();
	const size_t emptyIndex = batch.Append( {}, {} );
	TASK_CHECK( emptyIndex == batch.Results().size() );
	TASK_CHECK( batch.Done() );
	const WaveStats afterEmpty = batch.Stats();
	TASK_CHECK( beforeEmpty.nodeLoads == afterEmpty.nodeLoads &&
				beforeEmpty.triangleTests == afterEmpty.triangleTests &&
				beforeEmpty.completed == afterEmpty.completed );

	// Failed validation is atomic.
	std::vector<Ray> bad{ rays[0] };
	std::vector<WaveQuery> badQ{ WaveQuery::Nearest, WaveQuery::Any };	// size mismatch
	TASK_CHECK( ThrowsInvalid( [&] { batch.Append( bad, badQ ); } ) );
	TASK_CHECK( batch.Results().size() == 8 );
	TASK_CHECK( batch.Stats().completed == 8 );
	TASK_CHECK( batch.Done() );
	std::vector<Ray> nanRay{ Ray( bvhvec3( 0, 0, -8 ), bvhvec3( 0, 0, 1 ), 0.0f ) };	// bad t
	TASK_CHECK( ThrowsInvalid( [&] { batch.Append( nanRay, std::vector<WaveQuery>{ WaveQuery::Nearest } ); } ) );
	TASK_CHECK( batch.Results().size() == 8 );
	return 0;
}

int CaseResumeTwoBatchesInterleaved()
{
	GridScene grid; grid.Build();
	BVH b;
	b.settings.useSIMDifavailable = false;
	b.Build( grid.verts.data(), grid.triCount );
	std::vector<Ray> ra, rb;
	std::vector<WaveQuery> qa, qb;
	Rng rng;
	for ( int i = 0; i < 20; ++i )
	{
		ra.push_back( Ray( bvhvec3( rng.Range( -6, 6 ), rng.Range( -6, 6 ), -8 ),
						   bvhvec3( rng.Range( -0.5f, 0.5f ), rng.Range( -0.5f, 0.5f ), 2 ), 60 ) );
		qa.push_back( ( i % 2 ) ? WaveQuery::Any : WaveQuery::Nearest );
	}
	for ( int i = 0; i < 13; ++i )
	{
		rb.push_back( Ray( bvhvec3( rng.Range( -6, 6 ), rng.Range( -6, 6 ), -8 ),
						   bvhvec3( rng.Range( -0.8f, 0.8f ), rng.Range( -0.8f, 0.8f ), 1.8f ), 60 ) );
		qb.push_back( WaveQuery::Nearest );
	}
	Run controlA = RunBig( b, ra, qa );
	Run controlB = RunBig( b, rb, qb );

	WaveBatch A( b, ra, qa );
	WaveBatch B( b, rb, qb );
	unsigned guard = 0;
	while ( ( !A.Done() || !B.Done() ) && guard++ < 2000000u )
	{
		if ( !A.Done() ) { A.Step( 1 ); A.Step( 3 ); }
		if ( !B.Done() ) { B.Step( 2 ); B.Step( 1 ); }
	}
	TASK_CHECK( A.Done() && B.Done() );
	Run gotA; gotA.res = A.Results(); gotA.st = A.Stats();
	Run gotB; gotB.res = B.Results(); gotB.st = B.Stats();
	TASK_CHECK( CompareRuns( gotA, controlA ) == 0 );
	TASK_CHECK( CompareRuns( gotB, controlB ) == 0 );
	TASK_CHECK( CheckReference( b, ra, qa, gotA ) == 0 );
	TASK_CHECK( CheckReference( b, rb, qb, gotB ) == 0 );
	return 0;
}

int CaseResumeInvalidConstruction()
{
	const std::vector<bvhvec4> mv = MidLeafVerts();
	BVH b = MakeRootLeafBVH( mv, 3 );
	const Ray ok( bvhvec3( 0, 0, -5 ), bvhvec3( 0, 0, 1 ), 10 );
	TASK_CHECK( ThrowsInvalid( [&] { WaveBatch x( b, std::vector<Ray>{ ok }, std::vector<WaveQuery>{} ); } ) );
	TASK_CHECK( ThrowsInvalid( [&] { WaveBatch x( b, std::vector<Ray>{ ok },
											   std::vector<WaveQuery>{ (WaveQuery)99 } ); } ) );
	TASK_CHECK( ThrowsInvalid( [&] { WaveBatch x( b, std::vector<Ray>{ Ray( bvhvec3( 0, 0, -5 ), bvhvec3( 0, 0, 1 ), NAN ) },
											   std::vector<WaveQuery>{ WaveQuery::Nearest } ); } ) );
	TASK_CHECK( ThrowsInvalid( [&] { WaveBatch x( b, std::vector<Ray>{ Ray( bvhvec3( 0, 0, -5 ), bvhvec3( NAN, 0, 1 ), 10 ) },
											   std::vector<WaveQuery>{ WaveQuery::Nearest } ); } ) );
	TASK_CHECK( ThrowsInvalid( [&] { WaveBatch x( b, std::vector<Ray>{ Ray( bvhvec3( 0, 0, -5 ), bvhvec3( 0, 0, 0 ), 10 ) },
											   std::vector<WaveQuery>{ WaveQuery::Nearest } ); } ) );
	TASK_CHECK( ThrowsInvalid( [&] { WaveBatch x( b, std::vector<Ray>{ Ray( bvhvec3( 0, 0, -5 ), bvhvec3( -0.0f, -0.0f, -0.0f ), 10 ) },
											   std::vector<WaveQuery>{ WaveQuery::Nearest } ); } ) );
	TASK_CHECK( ThrowsInvalid( [&] { WaveBatch x( b, std::vector<Ray>{ Ray( bvhvec3( 0, 0, -5 ), bvhvec3( 0, 0, 1 ), 0.0f ) },
											   std::vector<WaveQuery>{ WaveQuery::Nearest } ); } ) );
	TASK_CHECK( ThrowsInvalid( [&] { WaveBatch x( b, std::vector<Ray>{ Ray( bvhvec3( 0, 0, -5 ), bvhvec3( 0, 0, 1 ), -1.0f ) },
											   std::vector<WaveQuery>{ WaveQuery::Nearest } ); } ) );
	TASK_CHECK( ThrowsInvalid( [&] { WaveBatch x( b, std::vector<Ray>{ Ray( bvhvec3( 0, 0, -5 ), bvhvec3( 0, 0, 1 ), INFINITY ) },
											   std::vector<WaveQuery>{ WaveQuery::Nearest } ); } ) );

	// Recognizable unsupported layouts are rejected, not silently traversed.
	BVH custom;
	custom.Build( []( uint32_t, bvhvec3& mn, bvhvec3& mx, void* )
	{
		mn = bvhvec3( -1, -1, -1 ); mx = bvhvec3( 1, 1, 1 );
	}, 1 );
	custom.customIntersect = []( Ray&, uint32_t, void* ) -> bool { return false; };
	TASK_CHECK( custom.hasCustomGeom() );
	TASK_CHECK( ThrowsInvalid( [&] { WaveBatch x( custom, std::vector<Ray>{ ok },
												  std::vector<WaveQuery>{ WaveQuery::Nearest } ); } ) );
	BVH aabb;
	std::vector<bvhvec4> boxes = { bvhvec4( -1, -1, -1, 0 ), bvhvec4( 1, 1, 1, 0 ) };
	aabb.BuildAABB( boxes.data(), 1 );
	TASK_CHECK( aabb.isOverAABBs() );
	TASK_CHECK( ThrowsInvalid( [&] { WaveBatch x( aabb, std::vector<Ray>{ ok },
												  std::vector<WaveQuery>{ WaveQuery::Nearest } ); } ) );
	// Empty (never built) BVH is legal and completes immediately.
	BVH empty;
	{
		WaveBatch x( empty, std::vector<Ray>{ ok, ok },
					 std::vector<WaveQuery>{ WaveQuery::Nearest, WaveQuery::Any } );
		TASK_CHECK( x.Done() );
		TASK_CHECK( x.Stats().completed == 2 );
		TASK_CHECK( x.Results()[0].state == WaveState::Miss );
	}
	return 0;
}

int CaseResumeExamplePpm()
{
	return CheckExamplePpmContent();
}

// ---------------------------------------------------------------------------
// Group opacity
// ---------------------------------------------------------------------------
// Two stacked triangles in one forced root leaf: prim0 at z=0 (its chosen
// micro cell is made transparent), prim1 at z=2 fully opaque.
struct OpacityScene
{
	std::vector<bvhvec4> verts;
	std::vector<uint32_t> opmap;
	uint32_t N = 2;
	// barycentric target on prim0, comfortably inside an N=2 micro cell.
	float u = 0.31f, v = 0.37f;
	uint32_t clearBit = 0;
	OpacityScene()
	{
		// prim0: triangle in z=0 plane with vertices (-1,-1),(1,-1),(0,1)
		PushTri( verts, bvhvec3( -1, -1, 0 ), bvhvec3( 1, -1, 0 ), bvhvec3( 0, 1, 0 ) );
		// prim1: same XY shape at z=2
		PushTri( verts, bvhvec3( -1, -1, 2 ), bvhvec3( 1, -1, 2 ), bvhvec3( 0, 1, 2 ) );
		const uint32_t wordsPerTri = ( N * N + 31 ) >> 5;	// N=2 -> 1 word
		opmap.assign( 2 * wordsPerTri, 0xFFFFFFFFu );
		clearBit = impl::tinybvh_opmap_index( u, v, N );
		opmap[0] &= ~( 1u << ( clearBit & 31 ) );			// prim0 cell transparent
	}
	// Ray through the chosen prim0 barycentric point, along +z.
	Ray FrontRay( float tmax = 20.0f ) const
	{
		// point = v0 + u*(v1-v0) + v*(v2-v0), with v0=(-1,-1)
		const float x = -1.0f + 2.0f * u + v;
		const float y = -1.0f + 2.0f * v;
		return Ray( bvhvec3( x, y, -5.0f ), bvhvec3( 0, 0, 1 ), tmax );
	}
};

int CaseOpacityTransparentBeforeOpaque()
{
	OpacityScene sc;
	BVH b = MakeRootLeafBVH( sc.verts, 2 );
	b.SetOpacityMicroMaps( sc.opmap.data(), sc.N );
	// The clear bit must correspond to the cell the ray actually hits; verify
	// the production rule agrees the front candidate is rejected.
	{
		Ray prod = sc.FrontRay( 20.0f );
		b.Intersect( prod );
		TASK_CHECK( prod.hit.prim == 1 );	// transparent front skipped, opaque back wins
		Ray occ = sc.FrontRay( 20.0f );
		TASK_CHECK( b.IsOccluded( occ ) );	// sees through front, blocked by back
		Ray shortBound = sc.FrontRay( 6.0f );	// bound between front t=5 and back t=7
		b.Intersect( shortBound );
		// Front cell is transparent (rejected, no tightening); the back prim is
		// outside the bound, so the ray keeps its input bound and reports miss.
		TASK_CHECK( shortBound.hit.t == 6.0f );
	}
	const Ray full = sc.FrontRay( 20.0f );
	const Ray between = sc.FrontRay( 6.0f );	// only the transparent front is in range

	std::vector<Ray> rays{ full, full, between };
	std::vector<WaveQuery> qs{ WaveQuery::Nearest, WaveQuery::Any, WaveQuery::Nearest };
	const Run r1 = RunSchedule( b, rays, qs, { 1 } );
	const Run rb = RunBig( b, rays, qs );
	TASK_CHECK( CompareRuns( r1, rb ) == 0 );

	// Lane 0 Nearest: must return the opaque BACK prim at t=7; the rejected
	// transparent front must not have tightened the bound.
	TASK_CHECK( rb.res[0].state == WaveState::Hit );
	TASK_CHECK( rb.res[0].ray.hit.prim == 1 );
	TASK_CHECK( std::fabs( rb.res[0].ray.hit.t - 7.0f ) < 1e-4f );
	// Lane 1 Any: occluded by the back after the transparent front.
	TASK_CHECK( rb.res[1].state == WaveState::Hit && rb.res[1].occluded );
	TASK_CHECK( rb.res[1].ray.hit.t == full.hit.t );	// Any ray preserved
	// Lane 2 Nearest with bound 6: front is transparent and there is no other
	// geometry in range -> Miss, input bound preserved.
	TASK_CHECK( rb.res[2].state == WaveState::Miss );
	TASK_CHECK( rb.res[2].ray.hit.t == between.hit.t );
	TASK_CHECK( CheckReference( b, rays, qs, rb ) == 0 );
	// Both prims were tested for the Nearest lane (no second algorithm).
	TASK_CHECK( rb.st.triangleTests >= 2 );
	return 0;
}

int CaseOpacityAnyEarlyStopCounts()
{
	// Forced root leaf with 4 distinct prims; prim0 is an opaque hit for the
	// Any lane, while a Nearest lane tests every prim.
	std::vector<bvhvec4> v;
	PushTri( v, bvhvec3( -2, -2, 0 ), bvhvec3( -1, -2, 0 ), bvhvec3( -1.5f, -1, 0 ) );	// prim0
	PushTri( v, bvhvec3( 1, -2, 0.2f ), bvhvec3( 2, -2, 0.2f ), bvhvec3( 1.5f, -1, 0.2f ) );	// prim1
	PushTri( v, bvhvec3( -0.5f, 1, 0 ), bvhvec3( 0.5f, 1, 0 ), bvhvec3( 0, 2, 0 ) );		// prim2
	PushTri( v, bvhvec3( -3, 3, -0.3f ), bvhvec3( -2, 3, -0.3f ), bvhvec3( -2.5f, 4, -0.3f ) );	// prim3
	BVH b = MakeRootLeafBVH( v, 4 );
	const Ray anyRay( bvhvec3( -1.5f, -1.6f, -5.0f ), bvhvec3( 0, 0, 2 ), 10.0f );	// hits prim0 first
	const Ray nearRay( bvhvec3( 0.0f, 1.5f, -5.0f ), bvhvec3( 0, 0, 2 ), 10.0f );		// hits prim2
	{
		Ray prod = anyRay;
		TASK_CHECK( b.IsOccluded( prod ) );
		const BruteHit bh = BruteNearest( b, anyRay );
		TASK_CHECK( bh.hit && bh.prim == 0 );
	}
	std::vector<Ray> rays{ anyRay, nearRay };
	std::vector<WaveQuery> qs{ WaveQuery::Any, WaveQuery::Nearest };
	const Run r1 = RunSchedule( b, rays, qs, { 1 } );
	const Run rb = RunBig( b, rays, qs );
	TASK_CHECK( CompareRuns( r1, rb ) == 0 );
	TASK_CHECK( rb.res[0].state == WaveState::Hit && rb.res[0].occluded );
	TASK_CHECK( rb.res[1].state == WaveState::Hit && rb.res[1].ray.hit.prim == 2 );
	// Op order is prim-major across the two lanes: prim0 tests both lanes
	// (Any hits and stops), then only the Nearest lane tests prim1..3.
	// triangleTests = 2 (prim0 row) + 3 (Nearest on prim1,2,3) = 5.
	TASK_CHECK( rb.st.nodeLoads == 1 && rb.st.boxTests == 0 );
	TASK_CHECK( rb.st.triangleTests == 5 );
	TASK_CHECK( rb.st.completed == 2 );

	// A second Any lane whose first prim is transparent must keep testing.
	OpacityScene sc;
	BVH ob = MakeRootLeafBVH( sc.verts, 2 );
	ob.SetOpacityMicroMaps( sc.opmap.data(), sc.N );
	const Ray transRay = sc.FrontRay( 20.0f );
	std::vector<Ray> tr{ transRay };
	std::vector<WaveQuery> tq{ WaveQuery::Any };
	const Run trun = RunBig( ob, tr, tq );
	TASK_CHECK( trun.res[0].occluded );	// transparent front then opaque back
	TASK_CHECK( trun.st.triangleTests == 2 );	// both prims tested, no early stop at transparent
	return 0;
}

int CaseOpacityFarClusterCulling()
{
	// Two mutually distant clusters; rays aimed at one cluster must never load
	// the other cluster's subtree.  No coordinate/count special-casing in the
	// kernel: this is ordinary AABB slab culling.
	std::vector<bvhvec4> v;
	// Cluster A around origin: a small 2x2 quad patch at z=0.
	PushTri( v, bvhvec3( -1, -1, 0 ), bvhvec3( 0, -1, 0 ), bvhvec3( 0, 0, 0 ) );
	PushTri( v, bvhvec3( -1, -1, 0 ), bvhvec3( 0, 0, 0 ), bvhvec3( -1, 0, 0 ) );
	PushTri( v, bvhvec3( 0, -1, 0 ), bvhvec3( 1, -1, 0 ), bvhvec3( 1, 0, 0 ) );
	PushTri( v, bvhvec3( 0, -1, 0 ), bvhvec3( 1, 0, 0 ), bvhvec3( 0, 0, 0 ) );
	// Cluster B around (40, 0, 0), far away in x.
	for ( int k = 0; k < 4; ++k )
	{
		const float ox = 40.0f + ( k & 1 ) * 1.2f;
		const float oy = ( k >> 1 ) * 1.2f - 0.6f;
		PushTri( v, bvhvec3( ox - 0.5f, oy - 0.5f, 0 ), bvhvec3( ox + 0.5f, oy - 0.5f, 0 ),
				 bvhvec3( ox, oy + 0.5f, 0 ) );
	}
	BVH b;
	b.settings.useSIMDifavailable = false;
	b.Build( v.data(), (uint32_t)v.size() / 3 );
	TASK_CHECK( b.usedNodes > 2 );

	std::vector<Ray> raysA, raysB, raysAll;
	std::vector<WaveQuery> qA, qB, qAll;
	// y rows stay strictly inside the cluster bounds (the exact-boundary
	// convention is exercised separately in the axis-zero case against the
	// production traversal).
	for ( int i = 0; i < 12; ++i )
	{
		const float x = -0.6f + 0.12f * ( i % 5 ), y = -0.45f + 0.2f * ( i / 5 );
		Ray ra( bvhvec3( x, y, -5 ), bvhvec3( 0, 0, 2 ), 20 );
		raysA.push_back( ra ); qA.push_back( WaveQuery::Nearest );
		raysAll.push_back( ra ); qAll.push_back( WaveQuery::Nearest );
	}
	for ( int i = 0; i < 12; ++i )
	{
		const float x = 39.6f + 0.2f * ( i % 5 ), y = -0.45f + 0.2f * ( i / 5 );
		Ray rb( bvhvec3( x, y, -5 ), bvhvec3( 0, 0, 2 ), 20 );
		raysB.push_back( rb ); qB.push_back( WaveQuery::Nearest );
		raysAll.push_back( rb ); qAll.push_back( WaveQuery::Nearest );
	}
	const Run runA = RunBig( b, raysA, qA );
	const Run runB = RunBig( b, raysB, qB );
	const Run runAll = RunBig( b, raysAll, qAll );
	TASK_CHECK( CheckReference( b, raysA, qA, runA ) == 0 );
	TASK_CHECK( CheckReference( b, raysB, qB, runB ) == 0 );
	// Real culling: each cluster-only wave loads strictly fewer nodes than the
	// whole tree and fewer than the combined wave (which visits both clusters).
	TASK_CHECK( runA.st.nodeLoads < b.usedNodes );
	TASK_CHECK( runB.st.nodeLoads < b.usedNodes );
	TASK_CHECK( runA.st.nodeLoads < runAll.st.nodeLoads );
	TASK_CHECK( runB.st.nodeLoads < runAll.st.nodeLoads );
	// Per-lane work is independent of batching; the combined wave's test counts
	// are exactly the sum of the two cluster-only waves.
	TASK_CHECK( runAll.st.triangleTests == runA.st.triangleTests + runB.st.triangleTests );
	TASK_CHECK( runAll.st.boxTests == runA.st.boxTests + runB.st.boxTests );
	TASK_CHECK( runA.st.triangleTests > 0 && runB.st.triangleTests > 0 );
	return 0;
}

int CaseOpacityRandomMaps()
{
	GridScene grid; grid.Build();
	BVH b;
	b.settings.useSIMDifavailable = false;
	b.Build( grid.verts.data(), grid.triCount );
	const uint32_t N = 2;
	const uint32_t wordsPerTri = ( N * N + 31 ) >> 5;
	std::vector<uint32_t> map( grid.triCount * wordsPerTri );
	Rng rng( 0xABCDEF01u );
	for ( uint32_t& w : map ) w = rng.Next();	// random micro-cell opacity
	b.SetOpacityMicroMaps( map.data(), N );

	std::vector<Ray> rays;
	std::vector<WaveQuery> qs;
	for ( int i = 0; i < 36; ++i )
	{
		const float x = rng.Range( -5.5f, 5.5f ), y = rng.Range( -5.5f, 5.5f );
		rays.push_back( Ray( bvhvec3( x, y, -8 ),
							 bvhvec3( rng.Range( -0.5f, 0.5f ), rng.Range( -0.5f, 0.5f ), rng.Range( 1.4f, 2.4f ) ),
							 60 ) );
		qs.push_back( ( i % 2 ) ? WaveQuery::Any : WaveQuery::Nearest );
	}
	const Run r1 = RunSchedule( b, rays, qs, { 1 } );
	const Run r7 = RunSchedule( b, rays, qs, { 7 } );
	const Run rb = RunBig( b, rays, qs );
	TASK_CHECK( CompareRuns( r1, rb ) == 0 );
	TASK_CHECK( CompareRuns( r7, rb ) == 0 );
	TASK_CHECK( CheckReference( b, rays, qs, rb ) == 0 );
	TASK_CHECK( CheckProductionOracle( b, rays, qs, rb ) == 0 );
	return 0;
}

} // namespace

// ---------------------------------------------------------------------------
// case registry (driver.c iterates task_cases and the three group names)
// ---------------------------------------------------------------------------
const struct task_case task_cases[] = {
	{ "masks",   "wide_multi_word_divergent",      CaseMasksWideDivergent },
	{ "masks",   "identical_129_node_merge",       CaseMasksIdenticalMerge },
	{ "masks",   "lengths_indexed_stride",          CaseMasksLengthsIndexedStride },
	{ "masks",   "axis_zero_nonunit_directions",    CaseMasksAxisZeroNonUnit },
	{ "masks",   "scalar_bundle_dispatch",          CaseMasksBundleDispatch },
	{ "resume",  "budget_schedule_invariance",      CaseResumeBudgetInvariance },
	{ "resume",  "step_accounting",                 CaseResumeStepAccounting },
	{ "resume",  "midleaf_append_early_prim",       CaseResumeMidLeafAppend },
	{ "resume",  "append_after_done_atomic",        CaseResumeAppendAfterDone },
	{ "resume",  "two_batches_interleaved",         CaseResumeTwoBatchesInterleaved },
	{ "resume",  "invalid_construction_and_layout", CaseResumeInvalidConstruction },
	{ "resume",  "example_ppm_shadow_content",      CaseResumeExamplePpm },
	{ "opacity", "transparent_before_opaque",       CaseOpacityTransparentBeforeOpaque },
	{ "opacity", "any_early_stop_counts",           CaseOpacityAnyEarlyStopCounts },
	{ "opacity", "far_cluster_box_culling",         CaseOpacityFarClusterCulling },
	{ "opacity", "random_micro_maps",              CaseOpacityRandomMaps },
};
const size_t task_case_count = sizeof( task_cases ) / sizeof( task_cases[0] );
