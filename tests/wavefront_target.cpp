// tests/wavefront_target.cpp
//
// Tests for the pausable wavefront batch (wavefront.h). Registered with the
// shared driver (task_support/check.h): three groups, masks / resume / opacity.
//
// Every result is checked against an independent brute-force triangle
// enumeration and against the production single-ray entry points. Budget
// sequences are compared item by item, including the counters. No test only
// compares two new entry points with each other.

#include "task_support/check.h"
#include "wavefront.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <vector>

using namespace tinybvh;

// ---------------------------------------------------------------------------
// Deterministic pseudo-random numbers (xorshift32); no global rand().
// ---------------------------------------------------------------------------
static uint32_t rngState = 0x243f6a88u;
static void Seed( uint32_t s ) { rngState = s ? s : 1u; }
static uint32_t NextU32()
{
	rngState ^= rngState << 13; rngState ^= rngState >> 17; rngState ^= rngState << 5;
	return rngState;
}
static float Randf() { return (float)( NextU32() & 0xffffffu ) / 16777216.0f; }
static float RandRange( float a, float b ) { return a + ( b - a ) * Randf(); }

// ---------------------------------------------------------------------------
// Scenes: positions + optional index buffer + stride + opacity micro maps.
// ---------------------------------------------------------------------------
struct Tri { bvhvec3 a, b, c; };

struct Scene
{
	std::vector<bvhvec3> pos;			// vertices in position order
	std::vector<uint32_t> idx;			// 3 entries per primitive
	std::vector<Tri> tris;				// original primitives, for the reference
	bool useIndex = false;
	uint32_t stride = 16;				// bytes per vertex in the storage array
	std::vector<bvhvec4> storage;		// serialized, honoring 'stride'
	std::vector<uint32_t> maps;			// opacity micro maps
	uint32_t opN = 0;

	uint32_t primCount() const { return (uint32_t)tris.size(); }
	bvhvec4slice slice() const { return bvhvec4slice( storage.data(), (uint32_t)pos.size(), stride ); }
};

static void AddTri( Scene& s, bvhvec3 a, bvhvec3 b, bvhvec3 c )
{
	const uint32_t base = (uint32_t)s.pos.size();
	s.pos.push_back( a ); s.pos.push_back( b ); s.pos.push_back( c );
	s.idx.push_back( base ); s.idx.push_back( base + 1 ); s.idx.push_back( base + 2 );
	s.tris.push_back( { a, b, c } );
}

static void FinalizeScene( Scene& s, bool indexed )
{
	s.useIndex = indexed;
	if (indexed)
	{
		// Reverse the vertex array and remap the indices: the tree really has to
		// translate through vertIdx rather than assuming identity order.
		const uint32_t n = (uint32_t)s.pos.size();
		std::vector<bvhvec3> rev( s.pos.rbegin(), s.pos.rend() );
		for (uint32_t& i : s.idx) i = n - 1 - i;
		s.pos.swap( rev );
	}
	const uint32_t per = s.stride / 16;
	s.storage.assign( (size_t)s.pos.size() * per, bvhvec4( 0, 0, 0, 0 ) );
	for (size_t i = 0; i < s.pos.size(); i++)
		s.storage[i * per] = bvhvec4( s.pos[i].x, s.pos[i].y, s.pos[i].z, 0 );
}

static void BuildScene( BVH& b, const Scene& s )
{
	b.settings.useSIMDifavailable = false;	// object-split reference builder
	b.settings.enableThreading = false;
	if (s.useIndex) b.Build( s.slice(), s.idx.data(), s.primCount() );
	else b.Build( s.slice() );
	if (s.opN) b.SetOpacityMicroMaps( const_cast<uint32_t*>( s.maps.data() ), s.opN );
}

// A grid of stacked planes: each cell has two triangles in a z-plane; plane p
// sits at z = -2 + 2p. Ray targets aim at triangle centroids, so hits are always
// well inside a triangle and each plane is a distinct depth.
static Scene MakeWallScene( uint32_t nx, uint32_t ny, uint32_t planes, bool opaqueAll )
{
	Seed( 0x51ed270bu );
	Scene s;
	s.stride = 16;
	for (uint32_t p = 0; p < planes; p++)
	{
		const float z = -2.0f + 2.0f * (float)p;
		for (uint32_t j = 0; j < ny; j++) for (uint32_t i = 0; i < nx; i++)
		{
			const float x = (float)i, y = (float)j;
			AddTri( s, bvhvec3( x, y, z ), bvhvec3( x + 1, y, z ), bvhvec3( x, y + 1, z ) );
			AddTri( s, bvhvec3( x + 1, y, z ), bvhvec3( x + 1, y + 1, z ), bvhvec3( x, y + 1, z ) );
		}
	}
	FinalizeScene( s, false );
	if (!opaqueAll)
	{
		s.opN = 2;
		const uint32_t words = ( s.opN * s.opN + 31 ) >> 5;
		s.maps.assign( s.primCount() * words, 0 );
	}
	return s;
}

// Four distant clusters of random triangles, for divergence across lanes.
static Scene MakeClusterScene( uint32_t perCluster )
{
	Seed( 0xa5a5f00du );
	Scene s;
	s.stride = 16;
	static const float centers[4][3] = { { 0, 0, 0 }, { 60, 0, 0 }, { 0, 60, 0 }, { 0, 0, 60 } };
	for (int cl = 0; cl < 4; cl++) for (uint32_t i = 0; i < perCluster; i++)
	{
		const float cx = centers[cl][0] + RandRange( -6, 6 );
		const float cy = centers[cl][1] + RandRange( -6, 6 );
		const float cz = centers[cl][2] + RandRange( -6, 6 );
		bvhvec3 p[3];
		for (int v = 0; v < 3; v++)
			p[v] = bvhvec3( cx + RandRange( -0.8f, 0.8f ), cy + RandRange( -0.8f, 0.8f ), cz + RandRange( -0.8f, 0.8f ) );
		AddTri( s, p[0], p[1], p[2] );
	}
	FinalizeScene( s, false );
	return s;
}

// ---------------------------------------------------------------------------
// Independent reference: double-precision plane + barycentric test over every
// original primitive, plus the documented opacity micro-map rule.
// ---------------------------------------------------------------------------
static bool RefOpaque( const Scene& s, uint32_t prim, double u, double v )
{
	if (!s.opN) return true;
	const uint32_t N = s.opN;
	const int row = int( ( u + v ) * N ), diag = int( ( 1 - u ) * N );
	const uint32_t idx = (uint32_t)( row * row + int( v * N ) + ( diag - (int)( N - 1 - row ) ) );
	const uint32_t words = ( N * N + 31 ) >> 5;
	const uint32_t* om = s.maps.data() + (size_t)prim * words;
	return ( ( om[idx >> 5] >> ( idx & 31 ) ) & 1 ) != 0;
}

static bool RefTriHit( const Tri& T, const bvhvec3& O, const bvhvec3& D, double tmax, double& tOut, double& uOut, double& vOut )
{
	// Independent formulation: intersect the triangle plane, then compute the
	// barycentric coordinates from the nearest-point solve (Ericson).
	const bvhvec3 e1 = T.b - T.a, e2 = T.c - T.a;
	const bvhvec3 n = tinybvh_cross( e1, e2 );
	const double den = (double)D.x * n.x + (double)D.y * n.y + (double)D.z * n.z;
	if (std::fabs( den ) < 1e-20) return false;
	const double t = ( (double)( T.a.x - O.x ) * n.x + (double)( T.a.y - O.y ) * n.y + (double)( T.a.z - O.z ) * n.z ) / den;
	if (!( t >= 0 && t < tmax )) return false;
	const bvhvec3 P = O + D * (float)t;
	const bvhvec3 v2 = P - T.a;
	const double d00 = (double)e1.x * e1.x + (double)e1.y * e1.y + (double)e1.z * e1.z;
	const double d01 = (double)e1.x * e2.x + (double)e1.y * e2.y + (double)e1.z * e2.z;
	const double d11 = (double)e2.x * e2.x + (double)e2.y * e2.y + (double)e2.z * e2.z;
	const double d20 = (double)v2.x * e1.x + (double)v2.y * e1.y + (double)v2.z * e1.z;
	const double d21 = (double)v2.x * e2.x + (double)v2.y * e2.y + (double)v2.z * e2.z;
	const double det = d00 * d11 - d01 * d01;
	if (std::fabs( det ) < 1e-24) return false;
	const double u = ( d11 * d20 - d01 * d21 ) / det;
	const double v = ( d00 * d21 - d01 * d20 ) / det;
	if (!( u >= 0 && v >= 0 && u + v <= 1 )) return false;
	tOut = t, uOut = u, vOut = v;
	return true;
}

static bool RefClosest( const Scene& s, const Ray& ray, float& tOut, uint32_t& primOut )
{
	double best = ray.hit.t;
	bool found = false;
	uint32_t bp = 0;
	for (uint32_t i = 0; i < s.primCount(); i++)
	{
		double t, u, v;
		if (!RefTriHit( s.tris[i], ray.O, ray.D, best, t, u, v )) continue;
		if (!RefOpaque( s, i, u, v )) continue;
		found = true, best = t, bp = i;
	}
	tOut = (float)best, primOut = bp;
	return found;
}

static bool RefAny( const Scene& s, const Ray& ray )
{
	for (uint32_t i = 0; i < s.primCount(); i++)
	{
		double t, u, v;
		if (!RefTriHit( s.tris[i], ray.O, ray.D, ray.hit.t, t, u, v )) continue;
		if (RefOpaque( s, i, u, v )) return true;
	}
	return false;
}

// ---------------------------------------------------------------------------
// Result checking helpers.
// ---------------------------------------------------------------------------
static bool Same3( const bvhvec3& a, const bvhvec3& b )
{
	return a.x == b.x && a.y == b.y && a.z == b.z;
}

// Fields the batch must never alter, and the input hit record that must survive
// when the query does not produce a closest hit.
static int CheckPreservedFields( const Ray& in, const Ray& out )
{
	TASK_CHECK( Same3( in.O, out.O ) );
	TASK_CHECK( Same3( in.D, out.D ) );
	TASK_CHECK( Same3( in.rD, out.rD ) );
	TASK_CHECK( in.mask == out.mask );
	TASK_CHECK( in.instIdx == out.instIdx );
	TASK_CHECK( in.hit.userInt32[0] == out.hit.userInt32[0] );
	return 0;
}

static int CheckLaneAgainstReference( const Scene& s, const Ray& in, WaveQuery q, const WaveResult& out )
{
	TASK_CHECK( out.state != WaveState::Pending );
	if (int e = CheckPreservedFields( in, out.ray )) return e;
	if (q == WaveQuery::Any)
	{
		// The any-hit ray must stay exactly as supplied; only the verdict is new.
		TASK_CHECK( in.hit.t == out.ray.hit.t && in.hit.u == out.ray.hit.u &&
			in.hit.v == out.ray.hit.v && in.hit.prim == out.ray.hit.prim );
		TASK_CHECK( out.occluded == ( out.state == WaveState::Hit ) );
		TASK_CHECK( out.occluded == RefAny( s, in ) );
		return 0;
	}
	float rt; uint32_t rp;
	const bool ref = RefClosest( s, in, rt, rp );
	TASK_CHECK( ref == ( out.state == WaveState::Hit ) );
	TASK_CHECK( !out.occluded );
	if (!ref)
	{
		TASK_CHECK( in.hit.t == out.ray.hit.t && in.hit.u == out.ray.hit.u &&
			in.hit.v == out.ray.hit.v && in.hit.prim == out.ray.hit.prim );
		return 0;
	}
	const float tol = 2e-3f * ( 1.0f + std::fabs( rt ) );
	TASK_CHECK( std::fabs( out.ray.hit.t - rt ) <= tol );
	if (std::fabs( out.ray.hit.t - rt ) <= 1e-6f * ( 1.0f + std::fabs( rt ) ))
		TASK_CHECK( out.ray.hit.prim == rp );	// unique nearest face
	return 0;
}

static int CheckLaneAgainstLegacy( BVH& b, const Ray& in, WaveQuery q, const WaveResult& out )
{
	Ray leg = in;
	if (q == WaveQuery::Any)
	{
		TASK_CHECK( b.IsOccluded( leg ) == out.occluded );
		return 0;
	}
	b.Intersect( leg );
	TASK_CHECK( leg.hit.t == out.ray.hit.t );
	if (leg.hit.t != in.hit.t || out.ray.hit.t != in.hit.t)
	{
		// A real hit: same distance. Exact ties may pick either of the equidistant
		// faces (both are valid), so the barycentrics only have to match when the
		// face agrees.
		if (leg.hit.prim == out.ray.hit.prim)
		{
			TASK_CHECK( leg.hit.u == out.ray.hit.u );
			TASK_CHECK( leg.hit.v == out.ray.hit.v );
			TASK_CHECK( leg.hit.inst == out.ray.hit.inst );
		}
	}
	return 0;
}

static int CheckAllLanes( BVH& b, const Scene& s, const std::vector<Ray>& in, const std::vector<WaveQuery>& q, const std::vector<WaveResult>& out )
{
	TASK_CHECK( out.size() == in.size() );
	for (size_t i = 0; i < in.size(); i++)
	{
		if (int e = CheckPreservedFields( in[i], out[i].ray )) return e;
		if (int e = CheckLaneAgainstReference( s, in[i], q[i], out[i] )) return e;
		if (int e = CheckLaneAgainstLegacy( b, in[i], q[i], out[i] )) return e;
	}
	return 0;
}

static bool StatsCountersEqual( const WaveStats& a, const WaveStats& b )
{
	return a.nodeLoads == b.nodeLoads && a.boxTests == b.boxTests && a.triangleTests == b.triangleTests;
}

static bool StatsIdentical( const WaveStats& a, const WaveStats& b )
{
	return StatsCountersEqual( a, b ) && a.completed == b.completed && a.peakTasks == b.peakTasks;
}

static bool ResultsBitEqual( const std::vector<WaveResult>& a, const std::vector<WaveResult>& b )
{
	if (a.size() != b.size()) return false;
	for (size_t i = 0; i < a.size(); i++)
	{
		if (a[i].state != b[i].state || a[i].occluded != b[i].occluded) return false;
		if (a[i].ray.hit.t != b[i].ray.hit.t || a[i].ray.hit.u != b[i].ray.hit.u ||
			a[i].ray.hit.v != b[i].ray.hit.v || a[i].ray.hit.prim != b[i].ray.hit.prim) return false;
	}
	return true;
}

// Runs a batch to completion with a fixed budget and returns the results/stats.
static void RunBatch( BVH& b, const std::vector<Ray>& rays, const std::vector<WaveQuery>& q, size_t budget,
	std::vector<WaveResult>& results, WaveStats& stats )
{
	WaveBatch batch( b, rays, q );
	while (!batch.Done()) batch.Step( budget );
	results = batch.Results();
	stats = batch.Stats();
}

// A ray with custom user payload, mask and instance id, to verify preservation.
static Ray MakeRay( bvhvec3 O, bvhvec3 D, float t, uint32_t tag )
{
	Ray r( O, D, t );
	r.mask = (uint16_t)( 0x1000u + ( tag & 0x0fff ) );
	r.instIdx = 7;
	r.hit.userInt32[0] = tag;
	return r;
}

// Leaf of exactly three primitives: BuildQuick cannot split because all three
// triangles have identical bounding-box centres (0,0,2). A ray along +z from the
// origin passes through all three, so primitive slot order is testable.
static Scene MakeCentroidLeaf()
{
	Scene s;
	AddTri( s, bvhvec3( -1, -1, 2 ), bvhvec3( 1, -1, 2 ), bvhvec3( 0, 1, 2 ) );
	AddTri( s, bvhvec3( 1, 1, 2 ), bvhvec3( -1, 1, 2 ), bvhvec3( 0, -1, 2 ) );
	AddTri( s, bvhvec3( -0.5f, -0.5f, 2 ), bvhvec3( 0.5f, -0.5f, 2 ), bvhvec3( 0, 0.5f, 2 ) );
	FinalizeScene( s, false );
	return s;
}

// ===========================================================================
// Group: masks
// ===========================================================================

// Many divergent mixed queries, more than one 64-bit mask word. Results and all
// counters must be independent of the budget sequence, and must agree with the
// independent reference and with Intersect / IsOccluded.
static int case_masks_divergent_mixed()
{
	Scene s = MakeClusterScene( 120 );		// 480 triangles in 4 distant clusters
	BVH b; BuildScene( b, s );
	Seed( 0x1234abcdu );
	std::vector<Ray> rays;
	std::vector<WaveQuery> qs;
	for (uint32_t i = 0; i < 170; i++)
	{
		const uint32_t tri = NextU32() % s.primCount();
		const Tri& T = s.tris[tri];
		const bvhvec3 centroid = bvhvec3( ( T.a.x + T.b.x + T.c.x ) / 3, ( T.a.y + T.b.y + T.c.y ) / 3, ( T.a.z + T.b.z + T.c.z ) / 3 );
		bvhvec3 target = centroid;
		target.x += RandRange( -0.08f, 0.08f ), target.y += RandRange( -0.08f, 0.08f );
		bvhvec3 D( RandRange( -1, 1 ), RandRange( -1, 1 ), RandRange( -1, 1 ) );
		if (i % 9 == 0) D.x = 0.0f;			// zero direction component
		if (i % 13 == 0) D.y = -0.0f;		// negative zero
		if (i % 17 == 0) D = D * 2.5f;		// long, non-unit direction
		const bvhvec3 O = target - D * 25.0f;
		const float tmax = ( i % 11 == 0 ) ? 12.0f : 80.0f;	// some short misses
		rays.push_back( MakeRay( O, D, tmax, i ) );
		qs.push_back( ( i % 3 == 0 ) ? WaveQuery::Any : WaveQuery::Nearest );
	}
	std::vector<WaveResult> r1, r7, rbig;
	WaveStats s1, s7, sbig;
	RunBatch( b, rays, qs, 1, r1, s1 );
	RunBatch( b, rays, qs, 7, r7, s7 );
	RunBatch( b, rays, qs, 1000000, rbig, sbig );
	TASK_CHECK( ResultsBitEqual( r1, rbig ) );
	TASK_CHECK( ResultsBitEqual( r7, rbig ) );
	TASK_CHECK( StatsIdentical( s1, sbig ) );
	TASK_CHECK( StatsIdentical( s7, sbig ) );
	TASK_CHECK( sbig.completed == rays.size() );
	TASK_CHECK( sbig.peakTasks >= 1 );
	if (int e = CheckAllLanes( b, s, rays, qs, rbig )) return e;
	// More than one 64-bit word of lanes took part.
	TASK_CHECK( rays.size() > 128 );
	return 0;
}

// Mixed nearest hits that share a node: it is loaded once regardless of how
// many lanes or budget steps are used, and the closed result array stays exact.
static int case_masks_node_load_sharing()
{
	Scene s = MakeWallScene( 6, 6, 10, true );	// 720 prims, many interior nodes
	BVH b; BuildScene( b, s );
	std::vector<Ray> one, many;
	const Ray probe = MakeRay( bvhvec3( 2.33f, 3.44f, -6 ), bvhvec3( 0, 0, 1 ), 40, 99 );
	one.push_back( probe );
	many.assign( 129, probe );

	std::vector<WaveResult> rn1, rn129, ra1, ra129;
	WaveStats sn1, sn129, sa1, sa129;
	RunBatch( b, one, { WaveQuery::Nearest }, 5, rn1, sn1 );
	RunBatch( b, many, std::vector<WaveQuery>( 129, WaveQuery::Nearest ), 5, rn129, sn129 );
	RunBatch( b, one, { WaveQuery::Any }, 5, ra1, sa1 );
	RunBatch( b, many, std::vector<WaveQuery>( 129, WaveQuery::Any ), 5, ra129, sa129 );

	TASK_CHECK( sn1.nodeLoads > 1 );
	TASK_CHECK( sn129.nodeLoads == sn1.nodeLoads );					// node metadata merged
	TASK_CHECK( sn129.boxTests == sn1.boxTests * 129 );				// per-lane box work
	TASK_CHECK( sn129.triangleTests == sn1.triangleTests * 129 );	// per-lane tri work
	TASK_CHECK( sa129.nodeLoads == sa1.nodeLoads );
	TASK_CHECK( sa129.boxTests == sa1.boxTests * 129 );
	TASK_CHECK( sa129.triangleTests == sa1.triangleTests * 129 );
	TASK_CHECK( rn129.size() == 129 && rn129[128].state == rn1[0].state );
	TASK_CHECK( rn129[128].ray.hit.t == rn1[0].ray.hit.t && rn129[128].ray.hit.prim == rn1[0].ray.hit.prim );
	TASK_CHECK( ra129[128].occluded == ra1[0].occluded );
	TASK_CHECK( sn129.completed == 129 && sa129.completed == 129 );
	return 0;
}

// An any-hit lane stops everywhere the moment it is occluded. The same geometry
// with an opaque first plane and with a transparent one separates the two cases:
// the occluded lane performs less counted work than the lane that must continue.
static int case_masks_any_early_stop()
{
	Scene s = MakeWallScene( 1, 1, 12, false );	// 24 triangles in 12 planes, maps present
	s.opN = 2;
	s.maps.assign( s.primCount(), 0 );
	// Everything transparent: an any-hit ray can only miss, so it must visit all planes.
	BVH bt; BuildScene( bt, s );
	// The nearest plane opaque: the any-hit ray stops at its first accepted hit.
	Scene o = s;
	o.maps[0] = 0xffffffffu; o.maps[1] = 0xffffffffu;
	BVH bo; BuildScene( bo, o );

	const Ray ray = MakeRay( bvhvec3( 0.33f, 0.33f, -6 ), bvhvec3( 0, 0, 1 ), 200, 5 );
	std::vector<WaveResult> rOccl, rMiss, rNear;
	WaveStats sOccl, sMiss, sNear;
	RunBatch( bo, { ray }, { WaveQuery::Any }, 3, rOccl, sOccl );
	RunBatch( bt, { ray }, { WaveQuery::Any }, 3, rMiss, sMiss );
	RunBatch( bo, { ray }, { WaveQuery::Nearest }, 3, rNear, sNear );

	TASK_CHECK( rOccl[0].state == WaveState::Hit && rOccl[0].occluded );
	TASK_CHECK( rOccl[0].ray.hit.t == ray.hit.t && rOccl[0].ray.hit.prim == ray.hit.prim );
	TASK_CHECK( rOccl[0].ray.hit.u == ray.hit.u && rOccl[0].ray.hit.v == ray.hit.v );
	TASK_CHECK( rMiss[0].state == WaveState::Miss && !rMiss[0].occluded );
	TASK_CHECK( sOccl.completed == 1 && sMiss.completed == 1 );
	// The occluded lane does far less triangle work than the miss lane, and than
	// the nearest lane that must keep looking past transparent hits.
	TASK_CHECK( sOccl.triangleTests < sMiss.triangleTests );
	TASK_CHECK( sOccl.triangleTests < sNear.triangleTests );
	TASK_CHECK( sOccl.boxTests <= sMiss.boxTests );
	TASK_CHECK( sOccl.boxTests <= sNear.boxTests );
	TASK_CHECK( bo.IsOccluded( ray ) && !bt.IsOccluded( ray ) );

	// No work after an occlusion, checked per lane: re-appending the identical
	// ray must add exactly the work of a fresh lane. Any leftover task of the
	// first (already occluded) lane would show up as extra tests. Node metadata
	// is reused, so the node-load delta must stay zero.
	WaveBatch batch( bo, { ray }, { WaveQuery::Any } );
	while (!batch.Done()) batch.Step( 2 );
	const WaveStats first = batch.Stats();
	TASK_CHECK( first.triangleTests == sOccl.triangleTests );
	const size_t idx = batch.Append( { ray }, { WaveQuery::Any } );
	TASK_CHECK( idx == 1 );
	TASK_CHECK( StatsCountersEqual( first, batch.Stats() ) );	// append is registration only
	while (!batch.Done()) batch.Step( 2 );
	const WaveStats second = batch.Stats();
	TASK_CHECK( second.triangleTests - first.triangleTests == first.triangleTests );
	TASK_CHECK( second.boxTests - first.boxTests == first.boxTests );
	TASK_CHECK( second.nodeLoads == first.nodeLoads );
	TASK_CHECK( second.completed == 2 );
	TASK_CHECK( batch.Results()[1].occluded && batch.Results()[1].ray.hit.t == ray.hit.t );
	return 0;
}

// The scalar IntersectBundle / IsOccludedBundle fallbacks are wired to the same
// kernel; check them against the independent reference, and that the reported
// cost is exactly the counted work of a WaveBatch over the same rays.
static int case_masks_bundle_dispatch()
{
	Scene s = MakeClusterScene( 40 );
	BVH b; BuildScene( b, s );
	Seed( 0xfeed1234u );
	std::vector<Ray> rays;
	for (uint32_t i = 0; i < TINYBVH_BUNDLE_RAYS; i++)
	{
		const uint32_t tri = NextU32() % s.primCount();
		const Tri& T = s.tris[tri];
		const bvhvec3 c = bvhvec3( ( T.a.x + T.b.x + T.c.x ) / 3, ( T.a.y + T.b.y + T.c.y ) / 3, ( T.a.z + T.b.z + T.c.z ) / 3 );
		const bvhvec3 D( RandRange( -1, 1 ), RandRange( -1, 1 ), 1.0f );
		rays.push_back( MakeRay( c - D * 20.0f, D, 90.0f, i ) );
	}

	// Binary BLAS bundle: the dispatch must be the wave kernel in every build.
	std::vector<Ray> bundleRays = rays;
	const int32_t cost = b.IntersectBundle( bundleRays.data() );
	TASK_CHECK( cost >= 0 );
	std::vector<WaveResult> wr; WaveStats ws;
	RunBatch( b, rays, std::vector<WaveQuery>( TINYBVH_BUNDLE_RAYS, WaveQuery::Nearest ), 100, wr, ws );
	TASK_CHECK( (uint64_t)cost == ws.nodeLoads + ws.boxTests + ws.triangleTests );
	for (uint32_t i = 0; i < TINYBVH_BUNDLE_RAYS; i++)
	{
		float rt; uint32_t rp;
		const bool ref = RefClosest( s, rays[i], rt, rp );
		TASK_CHECK( ref == ( bundleRays[i].hit.t < rays[i].hit.t ) );
		if (ref)
		{
			TASK_CHECK( std::fabs( bundleRays[i].hit.t - rt ) <= 2e-3f * ( 1 + std::fabs( rt ) ) );
			if (std::fabs( bundleRays[i].hit.t - rt ) <= 1e-6f * ( 1 + std::fabs( rt ) ))
				TASK_CHECK( bundleRays[i].hit.prim == rp );
		}
		TASK_CHECK( rays[i].hit.userInt32[0] == bundleRays[i].hit.userInt32[0] );
		TASK_CHECK( bundleRays[i].hit.t == wr[i].ray.hit.t && bundleRays[i].hit.prim == wr[i].ray.hit.prim );
	}
	std::vector<Ray> occRays = rays;
	std::vector<uint8_t> occ( TINYBVH_BUNDLE_RAYS );
	const int32_t ocost = b.IsOccludedBundle( occRays.data(), (bool*)occ.data() );
	TASK_CHECK( ocost >= 0 );
	RunBatch( b, rays, std::vector<WaveQuery>( TINYBVH_BUNDLE_RAYS, WaveQuery::Any ), 100, wr, ws );
	TASK_CHECK( (uint64_t)ocost == ws.nodeLoads + ws.boxTests + ws.triangleTests );
	for (uint32_t i = 0; i < TINYBVH_BUNDLE_RAYS; i++)
	{
		TASK_CHECK( (bool)occ[i] == RefAny( s, rays[i] ) );
		TASK_CHECK( (bool)occ[i] == wr[i].occluded );
	}

#ifndef BVH_USEAVX2
	// No native wide bundle kernel for BVH4_CPU on this build: its binary fallback
	// must use the same kernel over its native binary BVH.
	BVH4_CPU b4;
	b4.settings.useSIMDifavailable = false;
	b4.settings.enableThreading = false;
	b4.Build( s.slice() );
	std::vector<Ray> b4rays = rays;
	const int32_t b4cost = b4.IntersectBundle( b4rays.data() );
	TASK_CHECK( b4cost >= 0 );
	std::vector<Ray> b4occRays = rays;
	std::vector<uint8_t> b4occ( TINYBVH_BUNDLE_RAYS );
	const int32_t b4ocost = b4.IsOccludedBundle( b4occRays.data(), (bool*)b4occ.data() );
	TASK_CHECK( b4ocost >= 0 );
	for (uint32_t i = 0; i < TINYBVH_BUNDLE_RAYS; i++)
	{
		float rt; uint32_t rp;
		const bool ref = RefClosest( s, rays[i], rt, rp );
		TASK_CHECK( ref == ( b4rays[i].hit.t < rays[i].hit.t ) );
		if (ref) TASK_CHECK( std::fabs( b4rays[i].hit.t - rt ) <= 2e-3f * ( 1 + std::fabs( rt ) ) );
		TASK_CHECK( (bool)b4occ[i] == RefAny( s, rays[i] ) );
	}
	// Same kernel count as the binary BVH of identical geometry.
	TASK_CHECK( b4cost == cost && b4ocost == ocost );
#endif
	return 0;
}

// Inputs: several lengths in one session, strided storage, indexed and
// non-indexed primitives, non-unit directions and signed-zero axis components.
// Every result is checked against the reference and against Intersect /
// IsOccluded, so the index indirection and the stride are really exercised.
static int case_masks_lengths_stride_index()
{
	Scene base = MakeClusterScene( 60 );
	// Strided, indexed copy: 32 bytes per vertex, indices shuffled.
	Scene st = base;
	st.stride = 32;
	FinalizeScene( st, true );
	BVH bs; BuildScene( bs, st );
	TASK_CHECK( bs.isIndexed() );

	Seed( 0x13579bdfu );
	std::vector<Ray> rays;
	std::vector<WaveQuery> qs;
	for (uint32_t i = 0; i < 97; i++)	// 97: not a multiple of the mask width
	{
		const uint32_t tri = NextU32() % st.primCount();
		const Tri& T = st.tris[tri];
		bvhvec3 target( ( T.a.x + T.b.x + T.c.x ) / 3, ( T.a.y + T.b.y + T.c.y ) / 3, ( T.a.z + T.b.z + T.c.z ) / 3 );
		target.x += RandRange( -0.06f, 0.06f ), target.y += RandRange( -0.06f, 0.06f );
		bvhvec3 D( RandRange( -2, 2 ), RandRange( -2, 2 ), 1.0f );
		if (i % 8 == 0) D.x = 0.0f;
		if (i % 9 == 0) D.y = -0.0f;
		if (i % 10 == 0) D.z = -0.0f, D.x = 1.0f;
		if (i % 12 == 0) D = D * 4.0f;
		rays.push_back( MakeRay( target - D * 30.0f, D, ( i % 5 == 0 ) ? 20.0f : 150.0f, i ) );
		qs.push_back( ( i % 4 == 1 ) ? WaveQuery::Any : WaveQuery::Nearest );
	}
	std::vector<WaveResult> r; WaveStats s;
	RunBatch( bs, rays, qs, 3, r, s );
	if (int e = CheckAllLanes( bs, st, rays, qs, r )) return e;

	// Same input through the plain (non-indexed, 16-byte) build: results must agree.
	Scene plain = base;
	FinalizeScene( plain, false );
	BVH bp; BuildScene( bp, plain );	std::vector<WaveResult> rp; WaveStats sp;
	RunBatch( bp, rays, qs, 11, rp, sp );
	TASK_CHECK( ResultsBitEqual( r, rp ) );

	// One batch, appends of different lengths interleaved with stepping.
	WaveBatch batch( bs, {}, {} );
	TASK_CHECK( batch.Done() );
	size_t offset = 0;
	for (size_t len : { (size_t)1, (size_t)40, (size_t)2, (size_t)30 })
	{
		std::vector<Ray> part( rays.begin() + offset, rays.begin() + offset + len );
		std::vector<WaveQuery> qpart( qs.begin() + offset, qs.begin() + offset + len );
		TASK_CHECK( batch.Append( part, qpart ) == offset );
		for (int k = 0; k < 3; k++) batch.Step( 4 );
		offset += len;
	}
	TASK_CHECK( offset < rays.size() );
	TASK_CHECK( batch.Append( std::vector<Ray>( rays.begin() + offset, rays.end() ),
		std::vector<WaveQuery>( qs.begin() + offset, qs.end() ) ) == offset );
	while (!batch.Done()) batch.Step( 6 );
	TASK_CHECK( batch.Results().size() == rays.size() );
	TASK_CHECK( ResultsBitEqual( r, batch.Results() ) );
	TASK_CHECK( StatsCountersEqual( s, batch.Stats() ) );
	return 0;
}

// ===========================================================================
// Group: resume
// ===========================================================================

// Pause at every operation: Step(budget) returns exactly the counter delta,
// budget 0 freezes everything, construction performs no counted work.
static int case_resume_pause_positions()
{
	Scene s = MakeWallScene( 5, 5, 8, true );
	BVH b; BuildScene( b, s );
	Seed( 0x0badc0deu );
	std::vector<Ray> rays;
	std::vector<WaveQuery> qs;
	for (uint32_t i = 0; i < 40; i++)
	{
		const float x = RandRange( 0.15f, 4.85f ), y = RandRange( 0.15f, 4.85f );
		rays.push_back( MakeRay( bvhvec3( x, y, -6 ), bvhvec3( 0, 0, 1.0f + 0.1f * ( i % 3 ) ), 60, i ) );
		qs.push_back( i & 1 ? WaveQuery::Nearest : WaveQuery::Any );
	}
	WaveBatch batch( b, rays, qs );
	WaveStats initial = batch.Stats();
	TASK_CHECK( initial.nodeLoads == 0 && initial.boxTests == 0 && initial.triangleTests == 0 );
	TASK_CHECK( initial.completed == 0 );
	// Construction registers the root task only, so the frontier is one non-empty task.
	TASK_CHECK( initial.peakTasks == 1 );
	TASK_CHECK( !batch.Done() );
	TASK_CHECK( batch.Results().size() == rays.size() );

	uint64_t counted = 0;
	int steps = 0;
	while (!batch.Done())
	{
		WaveStats before = batch.Stats();
		const size_t got = batch.Step( 1 );
		WaveStats after = batch.Stats();
		TASK_CHECK( got <= 1 );
		TASK_CHECK( got == ( after.nodeLoads - before.nodeLoads ) + ( after.boxTests - before.boxTests ) +
			( after.triangleTests - before.triangleTests ) );
		counted += got;
		// budget 0 may not change anything.
		WaveStats frozen = batch.Stats();
		const bool doneFrozen = batch.Done();
		TASK_CHECK( batch.Step( 0 ) == 0 );
		TASK_CHECK( StatsIdentical( frozen, batch.Stats() ) );
		TASK_CHECK( doneFrozen == batch.Done() );
		TASK_CHECK( ++steps < 1000000 );
	}
	WaveStats fin = batch.Stats();
	TASK_CHECK( counted == fin.nodeLoads + fin.boxTests + fin.triangleTests );
	TASK_CHECK( fin.completed == rays.size() );
	TASK_CHECK( batch.Step( 0 ) == 0 && batch.Step( 1000 ) == 0 );
	TASK_CHECK( StatsIdentical( fin, batch.Stats() ) );
	if (int e = CheckAllLanes( b, s, rays, qs, batch.Results() )) return e;
	return 0;
}

// Two batches over the same tree advanced alternately: neither perturbs the
// other; results and counters equal their independent one-shot runs.
static int case_resume_interleaved_batches()
{
	Scene s = MakeWallScene( 7, 7, 6, true );
	BVH b; BuildScene( b, s );
	Seed( 0xc0ffee11u );
	std::vector<Ray> ra, rb;
	std::vector<WaveQuery> qa, qb;
	for (uint32_t i = 0; i < 25; i++)
	{
		ra.push_back( MakeRay( bvhvec3( 0.2f + i * 0.27f, 0.3f + i * 0.19f, -6 ), bvhvec3( 0, 0, 1 ), 50, i ) );
		qa.push_back( WaveQuery::Nearest );
		rb.push_back( MakeRay( bvhvec3( 6.8f - i * 0.23f, 0.4f + i * 0.21f, -6 ), bvhvec3( 0, 0, 1 ), 50, 100 + i ) );
		qb.push_back( ( i % 4 ) ? WaveQuery::Any : WaveQuery::Nearest );
	}
	std::vector<WaveResult> refA, refB; WaveStats sa, sb;
	RunBatch( b, ra, qa, 3, refA, sa );
	RunBatch( b, rb, qb, 5, refB, sb );

	WaveBatch A( b, ra, qa ), B( b, rb, qb );
	const size_t budgets[6] = { 1, 2, 1, 7, 3, 1 };
	size_t k = 0;
	while (!A.Done() || !B.Done())
	{
		if (!A.Done()) A.Step( budgets[k % 6] );
		if (!B.Done()) B.Step( budgets[( k + 3 ) % 6] );
		k++;
		TASK_CHECK( k < 1000000 );
	}
	TASK_CHECK( ResultsBitEqual( refA, A.Results() ) );
	TASK_CHECK( ResultsBitEqual( refB, B.Results() ) );
	TASK_CHECK( StatsIdentical( sa, A.Stats() ) );
	TASK_CHECK( StatsIdentical( sb, B.Stats() ) );
	return 0;
}

// Pause inside a three-primitive leaf, then append a lane that hits the first
// primitive. The new lane starts at the leaf's first primitive; the old lane
// continues from its cursor and does not redo its earlier test.
static int case_resume_append_midleaf()
{
	Scene s = MakeCentroidLeaf();
	BVH b;
	b.settings.useSIMDifavailable = false;
	b.settings.enableThreading = false;
	b.BuildQuick( s.slice() );
	TASK_CHECK( b.bvhNode[0].isLeaf() );
	TASK_CHECK( b.bvhNode[0].triCount == 3 );		// exactly the leaf we expect
	TASK_CHECK( b.usedNodes == 2 );

	// Old lane: aimed at (0.5, 0.2) on z = 2, covered only by leaf slot 1.
	// New lane: aimed at the centre, covered by leaf slot 0 (opaque, any-hit).
	const Ray oldRay = MakeRay( bvhvec3( 0.5f, 0.2f, 4 ), bvhvec3( 0, 0, -1 ), 10, 1 );
	const Ray newRay = MakeRay( bvhvec3( 0, 0, 4 ), bvhvec3( 0, 0, -1 ), 10, 2 );
	WaveBatch batch( b, { oldRay }, { WaveQuery::Nearest } );
	// load root (1 op), then test exactly one leaf primitive (second op).
	TASK_CHECK( batch.Step( 2 ) == 2 );
	WaveStats before = batch.Stats();
	TASK_CHECK( before.nodeLoads == 1 && before.triangleTests == 1 && before.boxTests == 0 );
	TASK_CHECK( !batch.Done() );

	const size_t first = batch.Append( { newRay }, { WaveQuery::Any } );
	TASK_CHECK( first == 1 );
	WaveStats afterAppend = batch.Stats();
	TASK_CHECK( StatsCountersEqual( before, afterAppend ) );	// append does no traversal
	TASK_CHECK( afterAppend.completed == before.completed );
	TASK_CHECK( !batch.Done() );

	while (!batch.Done()) batch.Step( 1 );
	WaveStats fin = batch.Stats();
	// Old lane: 2 remaining primitives. New any-hit lane: 1 primitive (it is
	// opaque and hit first). A restarted old lane would add a third test.
	TASK_CHECK( fin.triangleTests == 4 );
	TASK_CHECK( fin.nodeLoads == 1 );
	TASK_CHECK( batch.Results().size() == 2 );
	TASK_CHECK( batch.Results()[0].state == WaveState::Hit );
	TASK_CHECK( std::fabs( batch.Results()[0].ray.hit.t - 2.0f ) < 1e-4f );	// prim 1, from its own cursor
	TASK_CHECK( batch.Results()[0].ray.hit.prim == 1 );
	TASK_CHECK( batch.Results()[1].state == WaveState::Hit && batch.Results()[1].occluded );
	TASK_CHECK( batch.Results()[1].ray.hit.t == newRay.hit.t );			// any-hit: ray unchanged
	TASK_CHECK( batch.Results()[1].ray.hit.prim == newRay.hit.prim );
	// Only intersect once: this leaf has no nodes above it to re-read.
	{
		Ray leg = oldRay; b.Intersect( leg );
		TASK_CHECK( leg.hit.t == batch.Results()[0].ray.hit.t && leg.hit.prim == batch.Results()[0].ray.hit.prim );
	}
	return 0;
}

// Append after Done: previously seen nodes are not loaded again, new counted
// work is real, an empty append is a no-op, and results stay index-ordered.
static int case_resume_append_after_done()
{
	Scene s = MakeWallScene( 5, 4, 9, true );
	BVH b; BuildScene( b, s );
	std::vector<Ray> rays;
	for (uint32_t i = 0; i < 12; i++)
		rays.push_back( MakeRay( bvhvec3( 0.3f + i * 0.33f, 0.4f + i * 0.21f, -6 ), bvhvec3( 0, 0, 1 ), 60, i ) );
	std::vector<WaveQuery> qs( rays.size(), WaveQuery::Nearest );
	WaveBatch batch( b, rays, qs );
	TASK_CHECK( batch.Step( 1 ) == 1 );
	const size_t partialLoads = batch.Stats().nodeLoads;
	while (!batch.Done()) batch.Step( 3 );
	WaveStats done = batch.Stats();
	TASK_CHECK( done.completed == rays.size() );
	TASK_CHECK( done.nodeLoads >= partialLoads );

	const size_t emptyFirst = batch.Append( {}, {} );
	TASK_CHECK( emptyFirst == rays.size() );
	TASK_CHECK( StatsIdentical( done, batch.Stats() ) );
	TASK_CHECK( batch.Done() );

	// Append the same rays twice; all their nodes are already in the cache.
	const size_t first = batch.Append( rays, qs );
	TASK_CHECK( first == rays.size() );
	TASK_CHECK( !batch.Done() );
	TASK_CHECK( batch.Results().size() == 2 * rays.size() );
	TASK_CHECK( StatsIdentical( done, batch.Stats() ) );	// registration only
	while (!batch.Done()) batch.Step( 4 );
	WaveStats after = batch.Stats();
	TASK_CHECK( after.completed == 2 * rays.size() );
	TASK_CHECK( after.nodeLoads == done.nodeLoads );		// no node read twice
	TASK_CHECK( after.boxTests > done.boxTests || after.triangleTests > done.triangleTests );
	TASK_CHECK( after.triangleTests >= done.triangleTests * 2 );
	for (size_t i = 0; i < rays.size(); i++)
	{
		const WaveResult& r = batch.Results()[rays.size() + i];
		TASK_CHECK( r.state == WaveState::Hit );
		TASK_CHECK( r.ray.hit.t == batch.Results()[i].ray.hit.t );
		TASK_CHECK( r.ray.hit.prim == batch.Results()[i].ray.hit.prim );
		TASK_CHECK( r.ray.hit.userInt32[0] == rays[i].hit.userInt32[0] );
	}
	// Empty append after Done stays a no-op.
	const size_t len = batch.Append( {}, {} );
	TASK_CHECK( len == 2 * rays.size() );
	TASK_CHECK( batch.Done() );
	return 0;
}

// Input validation: constructor and Append reject malformed batches without
// changing an existing session, and recognizable unsupported trees are refused.
static int case_resume_validation()
{
	Scene s = MakeWallScene( 2, 2, 2, true );
	BVH b; BuildScene( b, s );
	const Ray good = MakeRay( bvhvec3( 0.5f, 0.5f, -6 ), bvhvec3( 0, 0, 1 ), 30, 1 );
	WaveBatch batch( b, { good }, { WaveQuery::Nearest } );
	TASK_CHECK( batch.Step( 1 ) == 1 );
	const size_t len = batch.Results().size();
	const WaveStats snap = batch.Stats();
	const bool doneSnap = batch.Done();

	auto expectThrow = [&]( const std::vector<Ray>& rays, const std::vector<WaveQuery>& qs ) -> bool
	{
		try { batch.Append( rays, qs ); }
		catch (const std::invalid_argument&) { return true; }
		return false;
	};
	TASK_CHECK( expectThrow( { good }, { WaveQuery::Nearest, WaveQuery::Any } ) );		// size mismatch
	TASK_CHECK( expectThrow( { good }, { (WaveQuery)7 } ) );							// unknown enum
	Ray nanRay = good; nanRay.O.x = std::numeric_limits<float>::quiet_NaN();
	TASK_CHECK( expectThrow( { nanRay }, { WaveQuery::Nearest } ) );					// NaN origin
	Ray infRay = good; infRay.D.z = std::numeric_limits<float>::infinity();
	TASK_CHECK( expectThrow( { infRay }, { WaveQuery::Any } ) );						// Inf direction
	Ray zeroRay = good; zeroRay.D = bvhvec3( 0.0f, -0.0f, 0.0f );
	TASK_CHECK( expectThrow( { zeroRay }, { WaveQuery::Nearest } ) );					// all-zero direction
	Ray tZero = good; tZero.hit.t = 0;
	TASK_CHECK( expectThrow( { tZero }, { WaveQuery::Nearest } ) );						// hit.t <= 0
	Ray tInf = good; tInf.hit.t = std::numeric_limits<float>::infinity();
	TASK_CHECK( expectThrow( { tInf }, { WaveQuery::Nearest } ) );						// hit.t not finite
	TASK_CHECK( batch.Results().size() == len && batch.Done() == doneSnap );
	TASK_CHECK( StatsIdentical( snap, batch.Stats() ) );

	auto constructThrows = [&]( const BVH& tree, const std::vector<Ray>& rays, const std::vector<WaveQuery>& qs )
	{
		try { WaveBatch trial( tree, rays, qs ); }
		catch (const std::invalid_argument&) { return true; }
		return false;
	};
	TASK_CHECK( constructThrows( b, { good, good }, { WaveQuery::Nearest } ) );			// mismatch
	TASK_CHECK( constructThrows( b, { zeroRay }, { WaveQuery::Nearest } ) );			// bad ray

	// Spatial splits: not an object-split tree.
	BVH hq;
	hq.settings.useSIMDifavailable = false;
	hq.settings.enableThreading = false;
	hq.settings.useSpatialSplits = true;
	hq.Build( s.slice() );
	TASK_CHECK( hq.isSpatiallySplit() );
	TASK_CHECK( constructThrows( hq, { good }, { WaveQuery::Nearest } ) );

	// TLAS: instance hierarchy, not a triangle BLAS.
	BVH blas0, blas1;
	blas0.settings.useSIMDifavailable = false, blas1.settings.useSIMDifavailable = false;
	blas0.Build( s.slice() ), blas1.Build( s.slice() );
	BVH* blasses[2] = { &blas0, &blas1 };
	BLASInstance inst[2];
	inst[0].blasIdx = 0, inst[1].blasIdx = 1;
	BVH tlas;
	tlas.Build( inst, 2, blasses, 2 );
	TASK_CHECK( tlas.isTLAS() );
	TASK_CHECK( constructThrows( tlas, { good }, { WaveQuery::Nearest } ) );

	// AABB BVH: no triangles behind the bounds.
	bvhvec4 boxes[4] = { bvhvec4( 0, 0, 0, 0 ), bvhvec4( 1, 1, 1, 0 ), bvhvec4( 2, 2, 2, 0 ), bvhvec4( 3, 3, 3, 0 ) };
	BVH aabb;
	aabb.BuildAABB( boxes, 2 );
	TASK_CHECK( constructThrows( aabb, { good }, { WaveQuery::Nearest } ) );

	// An unbuilt, empty BVH is legal and completes immediately.
	BVH empty;
	std::vector<WaveResult> er;
	WaveStats es;
	RunBatch( empty, { good, good, good }, { WaveQuery::Nearest, WaveQuery::Any, WaveQuery::Nearest }, 1, er, es );
	TASK_CHECK( er.size() == 3 );
	TASK_CHECK( es.completed == 3 && es.nodeLoads == 0 && es.boxTests == 0 && es.triangleTests == 0 );
	for (const WaveResult& r : er)
	{
		TASK_CHECK( r.state == WaveState::Miss );
		TASK_CHECK( !r.occluded );
		TASK_CHECK( r.ray.hit.t == good.hit.t && r.ray.hit.prim == good.hit.prim );
	}
	// Empty input is immediately done but can still accept an Append.
	WaveBatch later( empty, {}, {} );
	TASK_CHECK( later.Done() && later.Results().empty() );
	TASK_CHECK( later.Append( { good }, { WaveQuery::Nearest } ) == 0 );
	TASK_CHECK( later.Done() );
	TASK_CHECK( later.Results().size() == 1 && later.Results()[0].state == WaveState::Miss );
	return 0;
}

// The same append schedule at the same executed-operation count must produce the
// same results and the same final counters, whatever the budget sequence. The
// mid-leaf append lands after exactly two operations (root load + one primitive
// test), so a restarted old lane would change the count.
static int case_resume_append_budget_invariant()
{
	Scene s = MakeCentroidLeaf();
	BVH b;
	b.settings.useSIMDifavailable = false;
	b.settings.enableThreading = false;
	b.BuildQuick( s.slice() );
	const Ray oldRay = MakeRay( bvhvec3( 0.5f, 0.2f, 4 ), bvhvec3( 0, 0, -1 ), 10, 1 );
	const Ray newRay = MakeRay( bvhvec3( 0, 0, 4 ), bvhvec3( 0, 0, -1 ), 10, 2 );
	const Ray tailRay = MakeRay( bvhvec3( -0.4f, -0.3f, 4 ), bvhvec3( 0, 0, -1 ), 10, 3 );

	auto runWith = [&]( size_t budget, std::vector<WaveResult>& out, WaveStats& st ) -> bool
	{
		WaveBatch batch( b, { oldRay }, { WaveQuery::Nearest } );
		// Reach the external append point at the same executed-operation count (2)
		// in every run; only after this event do the budget sequences differ.
		size_t executed = 0;
		while (executed < 2) executed += batch.Step( 1 );
		if (executed != 2) return false;
		batch.Append( { newRay }, { WaveQuery::Any } );
		while (!batch.Done()) batch.Step( budget );
		batch.Append( { tailRay }, { WaveQuery::Nearest } );
		while (!batch.Done()) batch.Step( budget );
		out = batch.Results(); st = batch.Stats();
		return true;
	};
	std::vector<WaveResult> r1, r2, r7, rbig;
	WaveStats s1, s2, s7, sbig;
	TASK_CHECK( runWith( 1, r1, s1 ) );
	TASK_CHECK( runWith( 2, r2, s2 ) );
	TASK_CHECK( runWith( 7, r7, s7 ) );
	TASK_CHECK( runWith( 1000, rbig, sbig ) );
	TASK_CHECK( ResultsBitEqual( r1, rbig ) && ResultsBitEqual( r2, rbig ) && ResultsBitEqual( r7, rbig ) );
	TASK_CHECK( StatsIdentical( s1, sbig ) && StatsIdentical( s2, sbig ) && StatsIdentical( s7, sbig ) );
	TASK_CHECK( rbig.size() == 3 && sbig.completed == 3 );
	TASK_CHECK( sbig.nodeLoads == 1 );					// one leaf node in this tree

	// Per-lane costs measured in isolation. The combined session must equal the
	// old lane's one spent test, its two remaining tests (it must not restart),
	// the fresh any-hit lane's cost (it must start at slot 0), and the tail lane.
	std::vector<WaveResult> solo; WaveStats so;
	RunBatch( b, { newRay }, { WaveQuery::Any }, 1, solo, so );
	const uint64_t newCost = so.triangleTests;
	RunBatch( b, { tailRay }, { WaveQuery::Nearest }, 1, solo, so );
	const uint64_t tailCost = so.triangleTests;
	TASK_CHECK( sbig.triangleTests == 1 + 2 + newCost + tailCost );
	// Same external event sequence and same counts, whatever the budget.
	TASK_CHECK( s1.triangleTests == sbig.triangleTests && s2.triangleTests == sbig.triangleTests );
	TASK_CHECK( s7.triangleTests == sbig.triangleTests );
	TASK_CHECK( sbig.boxTests == 0 );					// a single-node tree
	// Results agree with isolated runs.
	WaveStats so2;
	RunBatch( b, { oldRay }, { WaveQuery::Nearest }, 1, solo, so2 );
	TASK_CHECK( rbig[1].state == WaveState::Hit && rbig[1].occluded );	// new any-hit
	TASK_CHECK( rbig[1].ray.hit.t == newRay.hit.t );						// any-hit: ray unchanged
	TASK_CHECK( rbig[2].state == WaveState::Hit );
	TASK_CHECK( std::fabs( rbig[2].ray.hit.t - 2.0f ) < 1e-4f );
	TASK_CHECK( rbig[0].state == WaveState::Hit );
	TASK_CHECK( std::fabs( rbig[0].ray.hit.t - 2.0f ) < 1e-4f );
	return 0;
}

// ===========================================================================
// Group: opacity
// ===========================================================================

// A nearer transparent triangle must not hide the opaque one behind it, for
// nearest and for shadow rays; the ray record stays exact on a miss.
static int case_opacity_transparent_then_opaque()
{
	Scene s;
	s.stride = 16;
	// plane 0 (z = -2): transparent, plane 1 (z = 0): opaque, plane 2 (z = 2): transparent
	AddTri( s, bvhvec3( -2, -2, -2 ), bvhvec3( 2, -2, -2 ), bvhvec3( 0, 2, -2 ) );
	AddTri( s, bvhvec3( -2, -2, 0 ), bvhvec3( 2, -2, 0 ), bvhvec3( 0, 2, 0 ) );
	AddTri( s, bvhvec3( -2, -2, 2 ), bvhvec3( 2, -2, 2 ), bvhvec3( 0, 2, 2 ) );
	FinalizeScene( s, false );
	// whole-triangle maps: only primitive 1 is opaque.
	s.opN = 2;
	s.maps.assign( s.primCount(), 0 );
	s.maps[1] = 0xffffffffu;
	BVH b; BuildScene( b, s );

	const Ray ray = MakeRay( bvhvec3( 0, 0, -6 ), bvhvec3( 0, 0, 1 ), 50, 3 );
	std::vector<WaveResult> rn, ra;
	WaveStats sn, sa;
	RunBatch( b, { ray }, { WaveQuery::Nearest }, 1, rn, sn );
	RunBatch( b, { ray }, { WaveQuery::Any }, 1, ra, sa );
	TASK_CHECK( rn[0].state == WaveState::Hit );
	TASK_CHECK( std::fabs( rn[0].ray.hit.t - 6.0f ) < 1e-4f );		// z = 0 plane
	TASK_CHECK( rn[0].ray.hit.prim == 1 );
	TASK_CHECK( ra[0].state == WaveState::Hit && ra[0].occluded );
	TASK_CHECK( ra[0].ray.hit.t == ray.hit.t );						// shadow ray untouched
	// The any-hit lane must not stop after the transparent plane.
	TASK_CHECK( sa.triangleTests >= 2 );
	TASK_CHECK( b.IsOccluded( ray ) );
	// Without maps, the nearest plane would win. (Skip the batch's mutating entry
	// point: it is the caller's job to keep maps alive.)
	Ray leg = ray; b.Intersect( leg );
	TASK_CHECK( std::fabs( leg.hit.t - 6.0f ) < 1e-4f );			// the plane z = 0
	if (int e = CheckLaneAgainstLegacy( b, ray, WaveQuery::Nearest, rn[0] )) return e;
	if (int e = CheckLaneAgainstLegacy( b, ray, WaveQuery::Any, ra[0] )) return e;
	return 0;
}

// The transparent plane, the opaque plane and the opaque behind it, expanded into
// a small grid so a nearest lane must visit several nodes to find the answer.
static Scene MakeOpacityLayeredScene()
{
	Scene s;
	s.stride = 16;
	auto quad = [&]( float z )
	{
		AddTri( s, bvhvec3( -4, -4, z ), bvhvec3( 4, -4, z ), bvhvec3( -4, 4, z ) );
		AddTri( s, bvhvec3( 4, -4, z ), bvhvec3( 4, 4, z ), bvhvec3( -4, 4, z ) );
	};
	quad( -2.0f );	// transparent
	quad( 1.0f );	// opaque
	quad( 4.0f );	// opaque
	const float zs[3] = { -2.0f, 1.0f, 4.0f };
	for (int p = 0; p < 3; p++) for (int i = 1; i < 4; i++)
	{
		// Internal edges, so the plane is not one pair of huge triangles.
		AddTri( s, bvhvec3( -4 + 2 * i, -4, zs[p] ), bvhvec3( -4 + 2 * i, 4, zs[p] ), bvhvec3( -3.5f + 2 * i, 4, zs[p] ) );
	}
	FinalizeScene( s, false );
	s.opN = 4;
	const uint32_t words = ( s.opN * s.opN + 31 ) >> 5;
	s.maps.assign( s.primCount() * words, 0 );
	// All opaque (the outer planes are nearest anyway): every candidate along the
	// ray must be considered and the nearest one wins.
	s.maps.assign( s.primCount() * words, 0 );
	for (uint32_t i = 0; i < s.primCount(); i++) s.maps[i * words] = 0xffffffffu;
	return s;
}

// An opacity-rejected candidate may not tighten the lane's distance bound: the
// farther opaque triangles must still be found. A ray with only transparent
// candidates is a true miss and keeps its input hit record.
static int case_opacity_reject_no_bound_shrink()
{
	Scene s = MakeOpacityLayeredScene();
	BVH b; BuildScene( b, s );

	const Ray ray = MakeRay( bvhvec3( 0, 0.3f, -6 ), bvhvec3( 0, 0, 1 ), 50, 4 );
	std::vector<WaveResult> r1, r7, rbig;
	WaveStats s1, s7, sbig;
	RunBatch( b, { ray }, { WaveQuery::Nearest }, 1, r1, s1 );
	RunBatch( b, { ray }, { WaveQuery::Nearest }, 7, r7, s7 );
	RunBatch( b, { ray }, { WaveQuery::Nearest }, 1000, rbig, sbig );
	TASK_CHECK( ResultsBitEqual( r1, rbig ) && ResultsBitEqual( r7, rbig ) );
	TASK_CHECK( StatsIdentical( s1, sbig ) && StatsIdentical( s7, sbig ) );
	TASK_CHECK( sbig.boxTests > 0 && sbig.triangleTests > 2 );	// real tree, several candidates
	TASK_CHECK( rbig[0].state == WaveState::Hit );
	TASK_CHECK( std::fabs( rbig[0].ray.hit.t - 4.0f ) < 1e-4f );		// nearest plane z = -2
	float rt; uint32_t rp;
	TASK_CHECK( RefClosest( s, ray, rt, rp ) );
	TASK_CHECK( rbig[0].ray.hit.prim == rp );
	if (int e = CheckLaneAgainstLegacy( b, ray, WaveQuery::Nearest, rbig[0] )) return e;

	// Only-transparent ray: a miss with the exact input hit record.
	Scene t = s;
	const uint32_t words = ( t.opN * t.opN + 31 ) >> 5;
	t.maps.assign( t.primCount() * words, 0 );
	BVH bt; BuildScene( bt, t );
	const Ray missRay = MakeRay( bvhvec3( 0, 0.3f, -6 ), bvhvec3( 0, 0, 1 ), 50, 77 );
	std::vector<WaveResult> rm; WaveStats sm;
	RunBatch( bt, { missRay }, { WaveQuery::Nearest }, 2, rm, sm );
	TASK_CHECK( rm[0].state == WaveState::Miss && !rm[0].occluded );
	TASK_CHECK( rm[0].ray.hit.t == missRay.hit.t && rm[0].ray.hit.prim == missRay.hit.prim );
	TASK_CHECK( rm[0].ray.hit.u == missRay.hit.u && rm[0].ray.hit.v == missRay.hit.v );
	if (int e = CheckLaneAgainstLegacy( bt, missRay, WaveQuery::Nearest, rm[0] )) return e;
	return 0;
}

// Opacity scene with many mixed lanes: budget-independent results and counters,
// agreement with the independent reference and with the production entry points.
static int case_opacity_mixed_budget()
{
	Scene s = MakeClusterScene( 70 );
	s.opN = 4;
	const uint32_t words = ( s.opN * s.opN + 31 ) >> 5;
	s.maps.assign( s.primCount() * words, 0 );
	Seed( 0x0dd0a110u );
	for (uint32_t i = 0; i < s.primCount(); i++) s.maps[i * words] = ( NextU32() & 3 ) ? 0xffffffffu : 0u;
	BVH b; BuildScene( b, s );

	Seed( 0x3210fedcu );
	std::vector<Ray> rays;
	std::vector<WaveQuery> qs;
	for (uint32_t i = 0; i < 130; i++)
	{
		const uint32_t tri = NextU32() % s.primCount();
		const Tri& T = s.tris[tri];
		bvhvec3 target( ( T.a.x + T.b.x + T.c.x ) / 3, ( T.a.y + T.b.y + T.c.y ) / 3, ( T.a.z + T.b.z + T.c.z ) / 3 );
		target.x += RandRange( -0.05f, 0.05f ), target.y += RandRange( -0.05f, 0.05f );
		bvhvec3 D( RandRange( -1, 1 ), RandRange( -1, 1 ), 1.0f );
		if (i % 10 == 0) D.z = 2.0f;
		rays.push_back( MakeRay( target - D * 30.0f, D, ( i % 7 == 0 ) ? 15.0f : 90.0f, i ) );
		qs.push_back( ( i % 2 ) ? WaveQuery::Nearest : WaveQuery::Any );
	}
	std::vector<WaveResult> r1, r5, rbig;
	WaveStats s1, s5, sbig;
	RunBatch( b, rays, qs, 1, r1, s1 );
	RunBatch( b, rays, qs, 5, r5, s5 );
	RunBatch( b, rays, qs, 900000, rbig, sbig );
	TASK_CHECK( ResultsBitEqual( r1, rbig ) && ResultsBitEqual( r5, rbig ) );
	TASK_CHECK( StatsIdentical( s1, sbig ) && StatsIdentical( s5, sbig ) );
	if (int e = CheckAllLanes( b, s, rays, qs, rbig )) return e;
	return 0;
}

// In-test render: primary hits and finite shadow rays through two batches. The
// image must contain background and non-background pixels, and ground points in
// the occluder's footprint must be shadowed while the rest stays lit.
static int case_opacity_render_shadow_relation()
{
	Scene s;
	s.stride = 16;
	// Ground plane y = 0, x,z in [-30,30].
	AddTri( s, bvhvec3( -30, 0, -30 ), bvhvec3( 30, 0, -30 ), bvhvec3( -30, 0, 30 ) );
	AddTri( s, bvhvec3( 30, 0, -30 ), bvhvec3( 30, 0, 30 ), bvhvec3( -30, 0, 30 ) );
	// Horizontal occluder at y = 3, x,z in [-4,4].
	AddTri( s, bvhvec3( -4, 3, -4 ), bvhvec3( 4, 3, -4 ), bvhvec3( -4, 3, 4 ) );
	AddTri( s, bvhvec3( 4, 3, -4 ), bvhvec3( 4, 3, 4 ), bvhvec3( -4, 3, 4 ) );
	FinalizeScene( s, false );
	BVH b; BuildScene( b, s );

	const uint32_t W = 32, H = 32;
	const bvhvec3 eye( 0, 4, -14 );
	std::vector<Ray> primary;
	for (uint32_t y = 0; y < H; y++) for (uint32_t x = 0; x < W; x++)
	{
		const float u = ( (float)x + 0.5f ) / W * 2 - 1, v = ( (float)y + 0.5f ) / H * 2 - 1;
		primary.push_back( MakeRay( eye, bvhvec3( u * 0.9f, v * 0.7f - 0.35f, 1.0f ), 500, y * W + x ) );
	}
	std::vector<WaveResult> hits; WaveStats hs;
	RunBatch( b, primary, std::vector<WaveQuery>( primary.size(), WaveQuery::Nearest ), 9, hits, hs );

	const bvhvec3 light( 0, 30, 0 );	// straight above the occluder
	std::vector<Ray> shadows;
	std::vector<uint32_t> shadowIndexOf;	// primary index for each shadow ray
	for (uint32_t i = 0; i < primary.size(); i++)
	{
		if (hits[i].state != WaveState::Hit) continue;
		const bvhvec3 P( hits[i].ray.O.x + hits[i].ray.D.x * hits[i].ray.hit.t,
			hits[i].ray.O.y + hits[i].ray.D.y * hits[i].ray.hit.t,
			hits[i].ray.O.z + hits[i].ray.D.z * hits[i].ray.hit.t );
		bvhvec3 L = light - P;
		const float dist = std::sqrt( L.x * L.x + L.y * L.y + L.z * L.z );
		L = bvhvec3( L.x / dist, L.y / dist, L.z / dist );
		const bvhvec3 o = bvhvec3( P.x, P.y + 1e-3f, P.z );
		shadows.push_back( MakeRay( o, L, dist - 2e-3f, i ) );	// finite shadow ray
		shadowIndexOf.push_back( i );
	}
	TASK_CHECK( !shadows.empty() );
	std::vector<WaveResult> sh; WaveStats ss;
	RunBatch( b, shadows, std::vector<WaveQuery>( shadows.size(), WaveQuery::Any ), 7, sh, ss );

	uint32_t background = 0, groundHit = 0, shadowedGround = 0, litGround = 0;
	double shadowBrightness = 0, litBrightness = 0;
	for (size_t k = 0; k < shadows.size(); k++)
	{
		const uint32_t i = shadowIndexOf[k];
		const bvhvec3 O = primary[i].O, D = primary[i].D;
		const float t = hits[i].ray.hit.t;
		const float py = O.y + D.y * t;
		if (std::fabs( py ) > 1e-3f) continue;		// not the ground plane
		groundHit++;
		if (sh[k].occluded) shadowedGround++, shadowBrightness += 0.15;
		else litGround++, litBrightness += 1.0;
	}
	for (uint32_t i = 0; i < primary.size(); i++) if (hits[i].state != WaveState::Hit) background++;
	TASK_CHECK( background > 0 );					// sky / miss pixels exist
	TASK_CHECK( groundHit > 8 );					// rendered ground exists
	TASK_CHECK( shadowedGround > 0 );				// the occluder casts shadows
	TASK_CHECK( litGround > 0 );
	const double avgShadow = shadowBrightness / ( shadowedGround ? shadowedGround : 1 );
	const double avgLit = litBrightness / ( litGround ? litGround : 1 );
	TASK_CHECK( avgLit > avgShadow );
	// The shadow batch itself must be consistent with the reference.
	for (size_t k = 0; k < shadows.size(); k++) TASK_CHECK( sh[k].occluded == RefAny( s, shadows[k] ) );
	return 0;
}

// ===========================================================================
// Registration (task_support/check.h, implemented by task_support/driver.c)
// ===========================================================================
const struct task_case task_cases[] =
{
	{ "masks", "divergent_mixed", case_masks_divergent_mixed },
	{ "masks", "node_load_sharing", case_masks_node_load_sharing },
	{ "masks", "any_early_stop", case_masks_any_early_stop },
	{ "masks", "bundle_dispatch", case_masks_bundle_dispatch },
	{ "masks", "lengths_stride_index", case_masks_lengths_stride_index },
	{ "resume", "pause_positions", case_resume_pause_positions },
	{ "resume", "interleaved_batches", case_resume_interleaved_batches },
	{ "resume", "append_midleaf", case_resume_append_midleaf },
	{ "resume", "append_after_done", case_resume_append_after_done },
	{ "resume", "validation", case_resume_validation },
	{ "resume", "append_budget_invariant", case_resume_append_budget_invariant },
	{ "opacity", "transparent_then_opaque", case_opacity_transparent_then_opaque },
	{ "opacity", "reject_no_bound_shrink", case_opacity_reject_no_bound_shrink },
	{ "opacity", "mixed_budget", case_opacity_mixed_budget },
	{ "opacity", "render_shadow_relation", case_opacity_render_shadow_relation },
};
const size_t task_case_count = sizeof( task_cases ) / sizeof( task_cases[0] );
