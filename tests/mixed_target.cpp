// Tests for the mixed-precision instance chain (tiny_bvh_mixed.h).
// Registered as task_cases so task_support/driver.c runs them in the
// precision, refresh and pipeline groups. No main() is defined here; every
// check goes through TASK_CHECK so the driver can count them.

#include "tiny_bvh_mixed.h"
#include "task_support/check.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace tinybvh;

// ---------------------------------------------------------------------------
// Local double-precision oracle: brute-force over every triangle of a local
// mesh, using the same double-value semantics but independent of the BVH.
// ---------------------------------------------------------------------------

struct D3 { double x, y, z; };

static D3 d3( const bvhdbl3& v ) { return D3{ v.x, v.y, v.z }; }
static D3 d3( const bvhvec4& v ) { return D3{ (double)v.x, (double)v.y, (double)v.z }; }
static D3 sub( const D3& a, const D3& b ) { return D3{ a.x - b.x, a.y - b.y, a.z - b.z }; }
static double dot( const D3& a, const D3& b ) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static D3 cross( const D3& a, const D3& b )
{
	return D3{ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}

// Independent double affine inverse (expanded cofactor form, no shared
// helper with the production code).
static void InvertAffineLocal( const bvhdblmat4& T, bvhdblmat4& out )
{
	const double* t = T.cell;
	double* i = out.cell;
	const double a00=t[0],a01=t[1],a02=t[2],a03=t[3];
	const double a10=t[4],a11=t[5],a12=t[6],a13=t[7];
	const double a20=t[8],a21=t[9],a22=t[10],a23=t[11];
	const double a30=t[12],a31=t[13],a32=t[14],a33=t[15];
	const double b00=a11*a22*a33-a11*a23*a32-a21*a12*a33+a21*a13*a32+a31*a12*a23-a31*a13*a22;
	const double b01=-a01*a22*a33+a01*a23*a32+a21*a02*a33-a21*a03*a32-a31*a02*a23+a31*a03*a22;
	const double b02=a01*a12*a33-a01*a13*a32-a11*a02*a33+a11*a03*a32+a31*a02*a13-a31*a03*a12;
	const double b03=-a01*a12*a23+a01*a13*a22+a11*a02*a23-a11*a03*a22-a21*a02*a13+a21*a03*a12;
	const double b10=-a10*a22*a33+a10*a23*a32+a20*a12*a33-a20*a13*a32-a30*a12*a23+a30*a13*a22;
	const double b11=a00*a22*a33-a00*a23*a32-a20*a02*a33+a20*a03*a32+a30*a02*a23-a30*a03*a22;
	const double b12=-a00*a12*a33+a00*a13*a32+a10*a02*a33-a10*a03*a32-a30*a02*a13+a30*a03*a12;
	const double b13=a00*a12*a23-a00*a13*a22-a10*a02*a23+a10*a03*a22+a20*a02*a13-a20*a03*a12;
	const double b20=a10*a21*a33-a10*a23*a31-a20*a11*a33+a20*a13*a31+a30*a11*a23-a30*a13*a21;
	const double b21=-a00*a21*a33+a00*a23*a31+a20*a01*a33-a20*a03*a31-a30*a01*a23+a30*a03*a21;
	const double b22=a00*a11*a33-a00*a13*a31-a10*a01*a33+a10*a03*a31+a30*a01*a13-a30*a03*a11;
	const double b23=-a00*a11*a23+a00*a13*a21+a10*a01*a23-a10*a03*a21-a20*a01*a13+a20*a03*a11;
	const double b30=-a10*a21*a32+a10*a22*a31+a20*a11*a32-a20*a12*a31-a30*a11*a22+a30*a12*a21;
	const double b31=a00*a21*a32-a00*a22*a31-a20*a01*a32+a20*a02*a31+a30*a01*a22-a30*a02*a21;
	const double b32=-a00*a11*a32+a00*a12*a31+a10*a01*a32-a10*a02*a31-a30*a01*a12+a30*a02*a11;
	const double b33=a00*a11*a22-a00*a12*a21-a10*a01*a22+a10*a02*a21+a20*a01*a12-a20*a02*a11;
	const double det=a00*b00+a01*b10+a02*b20+a03*b30;
	const double r = det == 0 ? 0.0 : 1.0 / det;
	i[0]=b00*r;i[1]=b01*r;i[2]=b02*r;i[3]=b03*r;
	i[4]=b10*r;i[5]=b11*r;i[6]=b12*r;i[7]=b13*r;
	i[8]=b20*r;i[9]=b21*r;i[10]=b22*r;i[11]=b23*r;
	i[12]=b30*r;i[13]=b31*r;i[14]=b32*r;i[15]=b33*r;
}

struct Mesh
{
	std::vector<bvhvec4> verts;		// 3 per triangle, float storage
	std::vector<uint32_t> indices;	// optional indexed variant
};

// A single-triangle reference mesh: (-1,-1,0), (1,-1,0), (0,1,0).
static Mesh QuadMesh()
{
	Mesh m;
	m.verts = { bvhvec4( -1, -1, 0, 0 ), bvhvec4( 1, -1, 0, 0 ), bvhvec4( 0, 1, 0, 0 ) };
	return m;
}

static D3 LocalVert( const Mesh& m, uint32_t prim, uint32_t k )
{
	if (!m.indices.empty()) return d3( m.verts[m.indices[prim * 3 + k] * 3] );
	return d3( m.verts[( prim * 3 + k )] );
}

// Brute-force Möller-Trumbore over the *local* triangles (the float vertices
// promoted one coordinate at a time), with the world ray mapped into local
// space by an independently computed double inverse. This mirrors the task's
// requirement of an independent local double triangle exhaustive check: it
// shares no BVH/tree traversal logic with the production path.
static bool OracleHit( const Mesh& m, const bvhdblmat4& T, const bvhdbl3& O, const bvhdbl3& D,
	double tmax, double& t, double& u, double& v, uint32_t& prim )
{
	bvhdblmat4 invT;
	InvertAffineLocal( T, invT );
	const bvhdbl3 LO = tinybvh_transform_point( O, invT );
	const bvhdbl3 LD = tinybvh_transform_vector( D, invT );
	const D3 O3 = d3( LO ), D3v = d3( LD );
	bool any = false;
	t = tmax;
	const uint32_t nTri = (uint32_t)( m.indices.empty() ? m.verts.size() / 3 : m.indices.size() / 3 );
	for (uint32_t p = 0; p < nTri; p++)
	{
		const D3 v0 = LocalVert( m, p, 0 ), v1 = LocalVert( m, p, 1 ), v2 = LocalVert( m, p, 2 );
		const D3 e1 = sub( v1, v0 ), e2 = sub( v2, v0 );
		const D3 h = cross( D3v, e2 );
		const double det = dot( e1, h );
		if (det == 0) continue;
		const double f = 1.0 / det;
		const D3 s = sub( O3, v0 );
		const double uu = f * dot( s, h );
		const D3 q = cross( s, e1 );
		const double vv = f * dot( D3v, q );
		const double tt = f * dot( e2, q );
		if (!( tt >= 0 && tt < t )) continue;
		if (!( uu >= 0 && vv >= 0 && uu + vv <= 1 )) continue;
		t = tt, u = uu, v = vv, prim = p, any = true;
	}
	return any;
}


// ---------------------------------------------------------------------------
// Helpers.
// ---------------------------------------------------------------------------

static const double FAR_BASE = (double)( 1ull << 40 );

static bvhdblmat4 Translate( double x, double y, double z )
{
	bvhdblmat4 m;
	m[3] = x, m[7] = y, m[11] = z;
	return m;
}

static bvhdblmat4 Affine( double m00, double m01, double m02, double m10, double m11, double m12,
	double m20, double m21, double m22, double tx, double ty, double tz )
{
	bvhdblmat4 m;
	m[0] = m00, m[1] = m01, m[2] = m02, m[3] = tx;
	m[4] = m10, m[5] = m11, m[6] = m12, m[7] = ty;
	m[8] = m20, m[9] = m21, m[10] = m22, m[11] = tz;
	return m;
}

static bvhdbl3 Promote( const bvhvec3& v ) { return bvhdbl3( (double)v.x, (double)v.y, (double)v.z ); }

static bool NearlyEqual( double a, double b, double tol ) { return std::fabs( a - b ) <= tol; }

static bool BaryMatches( const RayEx& r, double t, double u, double v )
{
	return NearlyEqual( r.hit.t, t, 1e-9 * ( 1.0 + std::fabs( t ) ) ) &&
		NearlyEqual( r.hit.u, u, 1e-9 ) && NearlyEqual( r.hit.v, v, 1e-9 );
}

// ---------------------------------------------------------------------------
// Case: the task's canonical far-coordinate example.
// ---------------------------------------------------------------------------

static int CaseFarCoordinateReference()
{
	Mesh mesh = QuadMesh();
	BVH blas;
	blas.Build( mesh.verts.data(), 1 );
	MixedInstance inst;
	inst.blas = &blas;
	inst.transform = Translate( FAR_BASE, 0.0, 8.0 );
	MixedBVH scene;
	scene.Build( &inst, 1 );

	const bvhdbl3 O( FAR_BASE + 0.125, -0.25, 0 );
	const bvhdbl3 D( 0, 0, 2 );	// not unit length: t is in this parameterization
	RayEx ray( O, D, 1e300, 0xFFFF );
	const int32_t cost = scene.Intersect( ray );
	TASK_CHECK( ray.hit.t == 4.0 );
	TASK_CHECK( ray.hit.u == 0.375 );
	TASK_CHECK( ray.hit.v == 0.375 );
	TASK_CHECK( ray.hit.prim == 0u );
	TASK_CHECK( ray.hit.inst == 0u );
	TASK_CHECK( cost > 0 );	// actual traversal cost from c_trav/c_int accounting

	// The same query through the independent local double oracle.
	double t, u, v;
	uint32_t prim;
	TASK_CHECK( OracleHit( mesh, inst.transform, O, D, 1e300, t, u, v, prim ) );
	TASK_CHECK( BaryMatches( ray, t, u, v ) );
	TASK_CHECK( prim == ray.hit.prim );
	return 0;
}

// ---------------------------------------------------------------------------
// Case: far coordinates across many rays, checked against the local oracle.
// Includes an instanced mesh that is shared by several distant instances.
// ---------------------------------------------------------------------------

static int CaseFarCoordinatesAndInstances()
{
	Mesh mesh = QuadMesh();
	BVH blas;
	blas.Build( mesh.verts.data(), 1 );
	MixedInstance instances[3];
	for (int i = 0; i < 3; i++) instances[i].blas = &blas;
	instances[0].transform = Translate( FAR_BASE, 0.0, 8.0 );
	instances[1].transform = Translate( FAR_BASE, 0.0, 12.0 );
	instances[2].transform = Translate( FAR_BASE + 1.0, 0.0, 20.0 );
	MixedBVH scene;
	scene.Build( instances, 3 );

	for (int i = 0; i < 16; i++)
	{
		const double sx = -0.8 + 0.1 * i;
		const bvhdbl3 O( FAR_BASE + 0.125 + sx * 0.01, -0.25, 0.0 );
		const bvhdbl3 D( 0, 0, 2 );
		RayEx ray( O, D, 1e300, 0xFFFF );
		scene.Intersect( ray );
		double best = 1e300, bt = 0, bu = 0, bv = 0; uint32_t bp = 0, bi = 0;
		for (int k = 0; k < 3; k++)
		{
			double t, u, v; uint32_t p;
			if (OracleHit( mesh, instances[k].transform, O, D, best, t, u, v, p ))
				best = t, bt = t, bu = u, bv = v, bp = p, bi = k;
		}
		if (best >= 1e300)
		{
			TASK_CHECK( ray.hit.t >= 1e300 );	// oracle saw nothing; traverser must agree
			continue;
		}
		TASK_CHECK( ray.hit.inst == bi );
		TASK_CHECK( ray.hit.prim == bp );
		TASK_CHECK( NearlyEqual( ray.hit.t, bt, 1e-9 * ( 1.0 + bt ) ) );
		TASK_CHECK( NearlyEqual( ray.hit.u, bu, 1e-9 ) );
		TASK_CHECK( NearlyEqual( ray.hit.v, bv, 1e-9 ) );
		(void)bp, (void)bu, (void)bv;
	}
	TASK_CHECK( scene.InstanceCount() == 3u );
	return 0;
}

// ---------------------------------------------------------------------------
// Case: non-unit direction and world O + t D parameterization.
// ---------------------------------------------------------------------------

static int CaseNonUnitDirection()
{
	Mesh mesh = QuadMesh();
	BVH blas;
	blas.Build( mesh.verts.data(), 1 );
	MixedInstance inst;
	inst.blas = &blas;
	inst.transform = Translate( FAR_BASE, 0.0, 8.0 );
	MixedBVH scene;
	scene.Build( &inst, 1 );

	// A direction of length ~5.008 reaches z=8 at t~1.6; the reported t stays
	// in this unnormalized parameterization, and the hit point is O + t D.
	const bvhdbl3 O( FAR_BASE + 0.125, -0.25, 0.0 );
	const bvhdbl3 D( 0.2, 0.1, 5.0 );
	RayEx ray( O, D, 1e300, 0xFFFF );
	scene.Intersect( ray );
	TASK_CHECK( ray.hit.t > 0.0 );
	const bvhdbl3 hitPoint = ray.O + ray.hit.t * ray.D;
	TASK_CHECK( NearlyEqual( hitPoint.z, 8.0, 1e-9 * 8.0 ) );	// world-space hit plane
	TASK_CHECK( NearlyEqual( ray.hit.u, 0.495, 1e-9 ) );
	TASK_CHECK( NearlyEqual( ray.hit.v, 0.455, 1e-9 ) );

	// The oracle must produce the same local parameter and barycentrics; the
	// world hit point O + tD matches the oracle's local hit after the
	// world->local transform (t is preserved by the affine map).
	double t, u, v;
	uint32_t prim;
	TASK_CHECK( OracleHit( mesh, inst.transform, O, D, 1e300, t, u, v, prim ) );
	TASK_CHECK( NearlyEqual( ray.hit.t, t, 1e-9 * ( 1.0 + t ) ) );
	TASK_CHECK( NearlyEqual( ray.hit.u, u, 1e-9 ) && NearlyEqual( ray.hit.v, v, 1e-9 ) );
	TASK_CHECK( ray.hit.prim == prim );
	return 0;
}

// ---------------------------------------------------------------------------
// Case: finite shadow windows; occlusion must not modify the ray.
// ---------------------------------------------------------------------------

static int CaseFiniteShadowWindow()
{
	Mesh mesh = QuadMesh();
	BVH blas;
	blas.Build( mesh.verts.data(), 1 );
	MixedInstance inst;
	inst.blas = &blas;
	inst.transform = Translate( FAR_BASE, 0.0, 8.0 );
	MixedBVH scene;
	scene.Build( &inst, 1 );

	const bvhdbl3 O( FAR_BASE + 0.125, -0.25, 0.0 );
	const bvhdbl3 D( 0, 0, 2 );
	// Triangle plane is at z=8, i.e. t=4.
	const RayEx probe( O, D, 1e300, 0xFFFF );
	TASK_CHECK( !scene.IsOccluded( RayEx( O, D, 4.0, 0xFFFF ) ) );	// strictly before t=4
	TASK_CHECK( !scene.IsOccluded( RayEx( O, D, 3.999, 0xFFFF ) ) );
	TASK_CHECK( scene.IsOccluded( RayEx( O, D, 4.0001, 0xFFFF ) ) );
	TASK_CHECK( scene.IsOccluded( RayEx( O, D, 5.0, 0xFFFF ) ) );

	// IsOccluded must not modify O, D, rD, mask, instIdx, hit or user data.
	RayEx original( O, D, 4.5, 0x00FF );
	original.instIdx = 7;
	original.hit.t = 9.0;
	original.hit.u = 0.25, original.hit.v = 0.5, original.hit.prim = 3, original.hit.inst = 4;
	original.hit.auxData = (void*)1;
	original.hit.userInt64[0] = 0xDEADBEEF;
	RayEx copy = original;
	const bool occluded = scene.IsOccluded( original );
	TASK_CHECK( occluded );
	TASK_CHECK( std::memcmp( &original, &copy, sizeof( RayEx ) ) == 0 );	// bit-identical
	(void)probe;
	return 0;
}

// ---------------------------------------------------------------------------
// Case: axis-parallel directions with +0 and -0 components.
// ---------------------------------------------------------------------------

static int CaseAxisParallelSignedZero()
{
	Mesh mesh = QuadMesh();
	BVH blas;
	blas.Build( mesh.verts.data(), 1 );
	MixedInstance inst;
	inst.blas = &blas;
	inst.transform = Translate( FAR_BASE, 0.0, 8.0 );
	MixedBVH scene;
	scene.Build( &inst, 1 );

	// Negative and positive zero in the direction components; only z matters.
	const double zeros[2] = { 0.0, -0.0 };
	for (int zi = 0; zi < 2; zi++) for (int yi = 0; yi < 2; yi++)
	{
		const bvhdbl3 O( FAR_BASE + 0.125, -0.25, 0.0 );
		const bvhdbl3 D( zeros[zi], zeros[yi], 2.0 );
		RayEx ray( O, D, 1e300, 0xFFFF );
		scene.Intersect( ray );
		TASK_CHECK( ray.hit.t == 4.0 );
		TASK_CHECK( NearlyEqual( ray.hit.u, 0.375, 1e-12 ) );
		TASK_CHECK( NearlyEqual( ray.hit.v, 0.375, 1e-12 ) );
	}
	// A truly axis-parallel ray on x only, starting exactly on the plane.
	RayEx sliver( bvhdbl3( FAR_BASE + 0.125, -0.25, 8.0 ), bvhdbl3( 2.0, 0.0, 0.0 ), 1e300, 0xFFFF );
	scene.Intersect( sliver );
	TASK_CHECK( sliver.hit.t >= 1e300 );	// coplanar direction: no valid t
	return 0;
}

// ---------------------------------------------------------------------------
// Case: indexed geometry with a vertex stride.
// ---------------------------------------------------------------------------

static int CaseIndexedStride()
{
	// Build a mesh stored with a non-default vertex stride (32 bytes, skipping
	// a float4 between vertices) and an index list that shares vertices.
	struct StridedVertex { float x, y, z, w, pad[4]; };
	std::vector<StridedVertex> storage( 6 );
	std::vector<uint32_t> indices;
	storage[0] = { -1, -1, 0, 0, { 0, 0, 0, 0 } };
	storage[1] = { 1, -1, 0, 0, { 0, 0, 0, 0 } };
	storage[2] = { 0, 1, 0, 0, { 0, 0, 0, 0 } };
	indices.push_back( 0 ), indices.push_back( 1 ), indices.push_back( 2 );

	BVH blas;
	blas.Build( bvhvec4slice( (const bvhvec4*)storage.data(), (uint32_t)storage.size(), (uint32_t)sizeof( StridedVertex ) ),
		indices.data(), 1 );
	MixedInstance inst;
	inst.blas = &blas;
	inst.transform = Translate( FAR_BASE, 0.0, 8.0 );
	MixedBVH scene;
	scene.Build( &inst, 1 );

	const bvhdbl3 O( FAR_BASE + 0.125, -0.25, 0 );
	const bvhdbl3 D( 0, 0, 2 );
	RayEx ray( O, D, 1e300, 0xFFFF );
	scene.Intersect( ray );
	TASK_CHECK( ray.hit.t == 4.0 );
	TASK_CHECK( ray.hit.u == 0.375 && ray.hit.v == 0.375 );
	TASK_CHECK( ray.hit.prim == 0u );

	// A second triangle sharing vertex 0 but placed elsewhere, so the index
	// path really is exercised for more than a single primitive.
	storage[3] = { -1, -1, 0, 0, { 0, 0, 0, 0 } };	// duplicate of 0, unused on purpose
	storage[4] = { 1, -1, 0, 0, { 0, 0, 0, 0 } };
	storage[5] = { 1, 1, 0, 0, { 0, 0, 0, 0 } };
	indices.push_back( 3 ), indices.push_back( 4 ), indices.push_back( 5 );
	BVH blas2;
	blas2.Build( bvhvec4slice( (const bvhvec4*)storage.data(), (uint32_t)storage.size(), (uint32_t)sizeof( StridedVertex ) ),
		indices.data(), 2 );
	MixedInstance inst2;
	inst2.blas = &blas2;
	inst2.transform = Translate( FAR_BASE, 0.0, 8.0 );
	MixedBVH scene2;
	scene2.Build( &inst2, 1 );
	RayEx r2( bvhdbl3( FAR_BASE + 0.75, 0.25, 0 ), D, 1e300, 0xFFFF );
	scene2.Intersect( r2 );
	TASK_CHECK( r2.hit.t > 0 && r2.hit.t < 1e300 );
	TASK_CHECK( r2.hit.prim == 1u );	// second triangle only
	return 0;
}

// ---------------------------------------------------------------------------
// Case: masks. Rejected near instances must not block farther accepted ones.
// ---------------------------------------------------------------------------

static int CaseMasks()
{
	Mesh mesh = QuadMesh();
	BVH blas;
	blas.Build( mesh.verts.data(), 1 );
	MixedInstance instances[3];
	for (int i = 0; i < 3; i++) instances[i].blas = &blas;
	instances[0].transform = Translate( FAR_BASE, 0.0, 8.0 );	// nearest: t=4
	instances[1].transform = Translate( FAR_BASE, 0.0, 12.0 );	// middle: t=6
	instances[2].transform = Translate( FAR_BASE, 0.0, 16.0 );	// farthest: t=8
	instances[0].mask = 0x0001;
	instances[1].mask = 0x0002;
	instances[2].mask = 0x0004;
	TASK_CHECK( MixedInstance().mask == 0xFFFF );	// default mask
	MixedBVH scene;
	scene.Build( instances, 3 );

	// Ray mask 0x0002: only the middle instance is eligible, so the near one
	// must not block it.
	RayEx r2( bvhdbl3( FAR_BASE + 0.125, -0.25, 0 ), bvhdbl3( 0, 0, 2 ), 1e300, 0x0002 );
	scene.Intersect( r2 );
	TASK_CHECK( r2.hit.t == 6.0 && r2.hit.inst == 1u && r2.hit.prim == 0u );
	// Mask 0x0004 -> farthest.
	RayEx r4( bvhdbl3( FAR_BASE + 0.125, -0.25, 0 ), bvhdbl3( 0, 0, 2 ), 1e300, 0x0004 );
	scene.Intersect( r4 );
	TASK_CHECK( r4.hit.t == 8.0 && r4.hit.inst == 2u );
	// Mask 0x0001 -> nearest.
	RayEx r1( bvhdbl3( FAR_BASE + 0.125, -0.25, 0 ), bvhdbl3( 0, 0, 2 ), 1e300, 0x0001 );
	scene.Intersect( r1 );
	TASK_CHECK( r1.hit.t == 4.0 && r1.hit.inst == 0u );
	// Mask 0x0006 -> middle and farthest; nearest rejected, middle wins.
	RayEx r6( bvhdbl3( FAR_BASE + 0.125, -0.25, 0 ), bvhdbl3( 0, 0, 2 ), 1e300, 0x0006 );
	scene.Intersect( r6 );
	TASK_CHECK( r6.hit.t == 6.0 && r6.hit.inst == 1u );
	// Mask 0x0000 -> nothing.
	RayEx r0( bvhdbl3( FAR_BASE + 0.125, -0.25, 0 ), bvhdbl3( 0, 0, 2 ), 1e300, 0x0000 );
	scene.Intersect( r0 );
	TASK_CHECK( r0.hit.t >= 1e300 );

	// Occlusion respects masks the same way: the near instance is rejected,
	// and the middle one is found within a finite window.
	TASK_CHECK( scene.IsOccluded( RayEx( bvhdbl3( FAR_BASE + 0.125, -0.25, 0 ), bvhdbl3( 0, 0, 2 ), 7.0, 0x0002 ) ) );
	TASK_CHECK( !scene.IsOccluded( RayEx( bvhdbl3( FAR_BASE + 0.125, -0.25, 0 ), bvhdbl3( 0, 0, 2 ), 5.0, 0x0002 ) ) );
	TASK_CHECK( !scene.IsOccluded( RayEx( bvhdbl3( FAR_BASE + 0.125, -0.25, 0 ), bvhdbl3( 0, 0, 2 ), 10.0, 0x0000 ) ) );

	// The same mesh with different masks on the same BLAS: two instances of
	// one grid, each pickable independently.
	TASK_CHECK( blas.triCount == 1 );
	return 0;
}

// ---------------------------------------------------------------------------
// Case: non-commutative (non-uniform scale, shear, mirror) affine transforms.
// ---------------------------------------------------------------------------

static int CaseNonCommutativeAffine()
{
	// Two linear parts that do not commute: a mirror + scale, and a shear.
	const bvhdblmat4 TF = Affine( -2, 1, 0.5, 0, 1, 0, 0, 0, 1, FAR_BASE, 0, 0 );	// mirror x, shear, scale
	const bvhdblmat4 TG = Affine( 1, 0.75, 0, 0, 1, 0.25, 0, 0, 1, FAR_BASE, 0, 0 );	// shear
	Mesh mesh = QuadMesh();
	BVH blas;
	blas.Build( mesh.verts.data(), 1 );

	// Apply TF and TG separately and verify the results differ (the matrices
	// really are non-commutative), then check each against the oracle.
	MixedInstance instA, instB;
	instA.blas = instB.blas = &blas;
	instA.transform = TF;
	instB.transform = TG;
	MixedBVH scene;
	MixedInstance both[2] = { instA, instB };
	scene.Build( both, 2 );

	const bvhdbl3 O( FAR_BASE + 0.4, 0.3, 0 );	// between the two images
	const bvhdbl3 D( 0, 0, 2 );
	RayEx ray( O, D, 1e300, 0xFFFF );
	scene.Intersect( ray );
	TASK_CHECK( ray.hit.t < 1e300 );
	{
		// Compare against the per-instance oracle and confirm the identities.
		double bt = 1e300, bu = 0, bv = 0; uint32_t bp = 0, bi = 0;
		for (int k = 0; k < 2; k++)
		{
			double t, u, v; uint32_t p;
			if (OracleHit( mesh, both[k].transform, O, D, bt, t, u, v, p ))
				bt = t, bu = u, bv = v, bp = p, bi = k;
		}
		TASK_CHECK( ray.hit.inst == bi && ray.hit.prim == bp );
		TASK_CHECK( NearlyEqual( ray.hit.t, bt, 1e-9 * ( 1.0 + bt ) ) );
		TASK_CHECK( NearlyEqual( ray.hit.u, bu, 1e-9 ) && NearlyEqual( ray.hit.v, bv, 1e-9 ) );
	}

	// Non-uniform scale, shear and mirror produce a valid finite affine inverse.
	// Probe each image through a *local* ray (origin (0,-1/3,-1), direction
	// (0,0,1)) that hits the triangle at its centroid with t = 1, u = v = 1/3;
	// the equivalent world ray is its affine image, and the affine transform
	// preserves both t and the barycentrics.
	auto probeOne = [&]( const bvhdblmat4& T ) -> bool
	{
		MixedInstance one;
		one.blas = &blas;
		one.transform = T;
		MixedBVH scene;
		scene.Build( &one, 1 );
		const bvhdbl3 localO( 0.0, -1.0 / 3.0, -1.0 ), localD( 0.0, 0.0, 1.0 );
		const bvhdbl3 worldO = tinybvh_transform_point( localO, T );
		const bvhdbl3 worldD = tinybvh_transform_vector( localD, T );
		RayEx ray( worldO, worldD, 1e300, 0xFFFF );
		scene.Intersect( ray );
		if (!( ray.hit.t < 1e300 )) return false;
		double t, u, v; uint32_t p;
		if (!OracleHit( mesh, T, worldO, worldD, 1e300, t, u, v, p )) return false;
		return NearlyEqual( ray.hit.t, t, 1e-9 * ( 1.0 + t ) ) &&
			NearlyEqual( ray.hit.u, 1.0 / 3.0, 1e-9 ) && NearlyEqual( ray.hit.v, 1.0 / 3.0, 1e-9 ) &&
			NearlyEqual( ray.hit.u, u, 1e-9 ) && NearlyEqual( ray.hit.v, v, 1e-9 ) && ray.hit.prim == p;
	};
	TASK_CHECK( probeOne( TF ) );
	TASK_CHECK( probeOne( TG ) );
	// The two directions (images of the same local direction) really differ:
	// TF and TG do not commute in their linear part.
	const bvhdbl3 dTF = tinybvh_transform_vector( bvhdbl3( 0, 0, 1 ), TF );
	const bvhdbl3 dTG = tinybvh_transform_vector( bvhdbl3( 0, 0, 1 ), TG );
	TASK_CHECK( !NearlyEqual( dTF.x, dTG.x, 1e-9 ) || !NearlyEqual( dTF.y, dTG.y, 1e-9 ) );
	return 0;
}

// ---------------------------------------------------------------------------
// Case: the ray's O, D, rD, mask, instIdx, hit and user data are preserved by
// Intersect apart from the hit fields the query is allowed to update.
// ---------------------------------------------------------------------------

static int CaseRayStatePreserved()
{
	Mesh mesh = QuadMesh();
	BVH blas;
	blas.Build( mesh.verts.data(), 1 );
	MixedInstance inst;
	inst.blas = &blas;
	inst.transform = Translate( FAR_BASE, 0.0, 8.0 );
	MixedBVH scene;
	scene.Build( &inst, 1 );

	const bvhdbl3 O( FAR_BASE + 0.125, -0.25, 0 ), D( 0, 0, 2 );
	RayEx ray( O, D, 1e300, 0x1234 );
	ray.instIdx = 3;
	ray.hit.u = 7.0, ray.hit.v = 8.0, ray.hit.prim = 42, ray.hit.inst = 5;
	ray.hit.auxData = (void*)0x1234;
	ray.hit.userInt32[0] = 99;
	scene.Intersect( ray );
	TASK_CHECK( ray.O.x == O.x && ray.O.y == O.y && ray.O.z == O.z );
	TASK_CHECK( ray.D.x == D.x && ray.D.y == D.y && ray.D.z == D.z );
	TASK_CHECK( ray.mask == 0x1234 );
	TASK_CHECK( ray.instIdx == 3u );
	TASK_CHECK( ray.hit.auxData == (void*)0x1234 );
	TASK_CHECK( ray.hit.userInt32[0] == 99 );
	TASK_CHECK( ray.hit.t == 4.0 );	// used the input hit.t as the closest-hit bound

	// A hit outside the input window is ignored: hit.t must stay untouched.
	RayEx clipped( O, D, 3.5, 0x1234 );
	clipped.hit.u = 0.1, clipped.hit.v = 0.2, clipped.hit.prim = 11, clipped.hit.inst = 12;
	scene.Intersect( clipped );
	TASK_CHECK( clipped.hit.t == 3.5 );
	TASK_CHECK( clipped.hit.u == 0.1 && clipped.hit.v == 0.2 );
	TASK_CHECK( clipped.hit.prim == 11u && clipped.hit.inst == 12u );

	// Multiple interleaved queries must not disturb each other or shared state.
	RayEx a( O, D, 1e300, 0xFFFF ), b( bvhdbl3( FAR_BASE - 1.5, 0.5, 0 ), D, 1e300, 0xFFFF );
	a.hit.t = 1e300, b.hit.t = 1e300;
	scene.Intersect( a );
	scene.Intersect( b );	// misses
	TASK_CHECK( b.hit.t >= 1e300 );
	scene.Intersect( a );	// re-query must be stable
	TASK_CHECK( a.hit.t == 4.0 && a.hit.prim == 0u && a.hit.inst == 0u );
	return 0;
}

// ---------------------------------------------------------------------------
// Refresh group: moving instances and deforming the source mesh.
// ---------------------------------------------------------------------------

// Snapshot of the top-level tree structure that Refit must preserve.
struct Topology
{
	uint64_t usedNodes = 0;
	std::vector<uint64_t> leftFirst, triCount;	// per node; children pointers / leaf ranges
	std::vector<uint64_t> primIdxCopy;
	uint64_t triCountTotal = 0;

	void Capture( const BVH_Double& top )
	{
		usedNodes = top.usedNodes;
		leftFirst.clear(), triCount.clear();
		for (uint64_t i = 0; i < usedNodes; i++)
		{
			leftFirst.push_back( top.bvhNode[i].leftFirst );
			triCount.push_back( top.bvhNode[i].triCount );
		}
		primIdxCopy.assign( top.primIdx, top.primIdx + top.triCount );
		triCountTotal = top.triCount;
	}
	// Structural equality: node links, leaf ranges and instance ordering equal;
	// bounds are allowed (and expected) to differ.
	int Compare( const BVH_Double& top ) const
	{
		if (usedNodes != top.usedNodes || triCountTotal != top.triCount) return 0;
		for (uint64_t i = 0; i < usedNodes; i++)
			if (leftFirst[i] != top.bvhNode[i].leftFirst || triCount[i] != top.bvhNode[i].triCount) return 0;
		for (uint64_t i = 0; i < triCountTotal; i++) if (primIdxCopy[i] != top.primIdx[i]) return 0;
		return 1;
	}
};

// Check that every node's bounds equal the exact min/max of the world-space
// instance bounds of its subtree (bottom-up from the same instance bounds the
// production code derives from), and that leaf ranges cover each instance.
static int BoundsConsistent( const BVH_Double& top, const std::vector<bvhdbl3>& worldMin,
	const std::vector<bvhdbl3>& worldMax )
{
	for (int64_t i = (int64_t)top.usedNodes - 1; i >= 0; i--)
	{
		if (i == 1) continue;
		const BVH_Double::BVHNode& n = top.bvhNode[i];
		bvhdbl3 mn( BVH_DBL_FAR ), mx( -BVH_DBL_FAR );
		if (n.isLeaf())
		{
			for (uint64_t j = 0; j < n.triCount; j++)
			{
				const uint64_t k = top.primIdx[n.leftFirst + j];
				mn = tinybvh_min( mn, worldMin[k] ), mx = tinybvh_max( mx, worldMax[k] );
			}
		}
		else
		{
			const BVH_Double::BVHNode& l = top.bvhNode[n.leftFirst];
			const BVH_Double::BVHNode& r = top.bvhNode[n.leftFirst + 1];
			mn = tinybvh_min( l.aabbMin, r.aabbMin ), mx = tinybvh_max( l.aabbMax, r.aabbMax );
		}
		if (!( n.aabbMin.x == mn.x && n.aabbMin.y == mn.y && n.aabbMin.z == mn.z )) return 0;
		if (!( n.aabbMax.x == mx.x && n.aabbMax.y == mx.y && n.aabbMax.z == mx.z )) return 0;
	}
	return 1;
}

static int CaseRefitMovingInstances()
{
	Mesh mesh = QuadMesh();
	BVH blas;
	blas.Build( mesh.verts.data(), 1 );
	MixedInstance instances[3];
	for (int i = 0; i < 3; i++) instances[i].blas = &blas;
	instances[0].transform = Translate( FAR_BASE - 4.0, 0.0, 8.0 );
	instances[1].transform = Translate( FAR_BASE, 0.0, 12.0 );
	instances[2].transform = Translate( FAR_BASE + 4.0, 0.0, 16.0 );
	MixedBVH scene;
	scene.Build( instances, 3 );

	Topology before;
	before.Capture( scene.TopLevel() );
	const uint32_t nodesBefore = (uint32_t)scene.TopLevel().usedNodes;

	// Continuous motion: step transforms, Refit each step, and verify that the
	// old and new positions both behave correctly.
	std::vector<bvhdbl3> wmin( 3 ), wmax( 3 );
	for (int step = 0; step < 8; step++)
	{
		for (int i = 0; i < 3; i++)
		{
			const double shift = 0.5 * step + 0.25 * i;
			instances[i].transform = Translate( FAR_BASE - 4.0 + shift, 0.0, 8.0 + 4.0 * i + 0.5 * step );
			// Exact world bounds for this step, from the local mesh corners.
			// The exact world bounds the production bounds derive from: the BLAS
			// root box corners promoted to double, then transformed.
			const bvhdbl3 bmin = Promote( blas.aabbMin ), bmax = Promote( blas.aabbMax );
			bvhdbl3 mn( BVH_DBL_FAR ), mx( -BVH_DBL_FAR );
			for (int corner = 0; corner < 8; corner++)
			{
				const bvhdbl3 local( corner & 1 ? bmax.x : bmin.x, corner & 2 ? bmax.y : bmin.y,
					corner & 4 ? bmax.z : bmin.z );
				const bvhdbl3 w = tinybvh_transform_point( local, instances[i].transform );
				mn = tinybvh_min( mn, w ), mx = tinybvh_max( mx, w );
			}
			wmin[i] = mn, wmax[i] = mx;
		}
		scene.Refit();
		// Topology is intact: same node count, links, leaf ranges, instance order.
		TASK_CHECK( before.Compare( scene.TopLevel() ) );
		TASK_CHECK( scene.TopLevel().usedNodes == nodesBefore );
		TASK_CHECK( BoundsConsistent( scene.TopLevel(), wmin, wmax ) );

		// The new position is hit at the expected (moved) distance, and the
		// old position no longer occludes.
		const double z0 = 8.0 + 0.5 * step;	// instance 0's current plane
		const bvhdbl3 O( FAR_BASE - 4.0 + 0.5 * step + 0.125, -0.25, 0.0 );
		RayEx ray( O, bvhdbl3( 0, 0, 2 ), 1e300, 0xFFFF );
		scene.Intersect( ray );
		// The nearest image along this ray is instance 0 at t = z0 / 2.
		TASK_CHECK( ray.hit.inst == 0u && ray.hit.prim == 0u );
		TASK_CHECK( NearlyEqual( ray.hit.t, z0 / 2.0, 1e-9 * ( 1.0 + z0 ) ) );
		// Old position: once instance 0 has moved far enough in x, the world
		// point it used to occupy is empty. The old centre (FAR_BASE-4, y=-0.25)
		// is outside every instance's local footprint now, so a full ray there
		// must miss; this would hit at t=4 had Refit/traversal used stale data.
		if (0.5 * step >= 1.0)
		{
			RayEx oldRay( bvhdbl3( FAR_BASE - 4.0 + 0.125, -0.25, 0.0 ), bvhdbl3( 0, 0, 2 ), 1e300, 0xFFFF );
			scene.Intersect( oldRay );
			TASK_CHECK( oldRay.hit.t >= 1e300 );	// the old world position is no longer occupied
		}
		// The per-instance oracle agrees on the new position.
		double bt = 1e300, bu = 0, bv = 0; uint32_t bp = 0, bi = 0;
		for (int k = 0; k < 3; k++)
		{
			double t, u, v; uint32_t p;
			if (OracleHit( mesh, instances[k].transform, O, bvhdbl3( 0, 0, 2 ), bt, t, u, v, p ))
				bt = t, bu = u, bv = v, bp = p, bi = k;
		}
		TASK_CHECK( ray.hit.inst == bi && ray.hit.prim == bp );
		TASK_CHECK( NearlyEqual( ray.hit.t, bt, 1e-9 * ( 1.0 + bt ) ) );
	}
	return 0;
}

static int CaseRefitDeformedMeshAndMask()
{
	// Deform the shared source mesh, refit the BLAS, change opacity masks on
	// the instances, then MixedBVH::Refit must pick up both.
	Mesh mesh = QuadMesh();
	BVH blas;
	blas.Build( mesh.verts.data(), 1 );
	MixedInstance instances[2];
	for (int i = 0; i < 2; i++) instances[i].blas = &blas;
	instances[0].transform = Translate( FAR_BASE, 0.0, 8.0 );
	instances[1].transform = Translate( FAR_BASE + 0.5, 1.0, 8.0 );	// offset in y
	MixedBVH scene;
	scene.Build( instances, 2 );
	Topology before;
	before.Capture( scene.TopLevel() );

	// Move the local triangle (shared by both instances) and refit the BLAS.
	mesh.verts[0] = bvhvec4( -1, -1, 2, 0 );	// plane tilted forward
	mesh.verts[1] = bvhvec4( 1, -1, 2, 0 );
	mesh.verts[2] = bvhvec4( 0, 1, 0, 0 );
	blas.Refit();

	scene.Refit();
	// Bounds must grow/shrink with the deformed mesh; topology must be kept.
	TASK_CHECK( before.Compare( scene.TopLevel() ) );
	TASK_CHECK( scene.TopLevel().aabbMax.z > 8.0 );	// deformed triangle extends past z=8

	// Masks are instance data that Refit leaves in place and honours.
	instances[0].mask = 0x0002;	// reject instance 0
	RayEx ray( bvhdbl3( FAR_BASE + 0.125, -0.25, 0 ), bvhdbl3( 0, 0, 2 ), 1e300, 0x0001 );
	scene.Intersect( ray );
	TASK_CHECK( ray.hit.t >= 1e300 );	// instance 0 is masked out, instance 1 is offset in y
	RayEx ray2( bvhdbl3( FAR_BASE + 0.625, 0.75, 0 ), bvhdbl3( 0, 0, 2 ), 1e300, 0x0002 );
	scene.Intersect( ray2 );
	TASK_CHECK( ray2.hit.t < 1e300 && ray2.hit.inst == 1u );

	// Refit also updates the cached inverse transform, so a changed shear is
	// picked up. Probe with the affine image of a local ray that hits the
	// deformed triangle at its centroid (t = 1, u = v = 1/3).
	instances[0].mask = 0xFFFF;
	instances[0].transform = Affine( 1, 0.25, 0, 0, 1, 0, 0, 0, 1, FAR_BASE, 0, 0 );
	scene.Refit();
	TASK_CHECK( before.Compare( scene.TopLevel() ) );
	{
		const bvhdbl3 localO( 0.0, -1.0 / 3.0, -1.0 ), localD( 0.0, 0.0, 1.0 );
		const bvhdbl3 worldO = tinybvh_transform_point( localO, instances[0].transform );
		const bvhdbl3 worldD = tinybvh_transform_vector( localD, instances[0].transform );
		RayEx r( worldO, worldD, 1e300, 0x0001 );
		scene.Intersect( r );
		TASK_CHECK( r.hit.t < 1e300 && r.hit.inst == 0u );
		TASK_CHECK( NearlyEqual( r.hit.t, 7.0 / 3.0, 1e-9 ) );
		TASK_CHECK( NearlyEqual( r.hit.u, 1.0 / 3.0, 1e-9 ) && NearlyEqual( r.hit.v, 1.0 / 3.0, 1e-9 ) );
	}
	return 0;
}

// ---------------------------------------------------------------------------
// Pipeline group: read the PPM produced by examples/mixed_preview.cpp.
// ---------------------------------------------------------------------------

// Minimal P3 parser: header + actual pixel count/values.
static bool ParsePPM( const char* path, int& w, int& h, int& maxv, std::vector<unsigned char>& pixels )
{
	std::FILE* f = std::fopen( path, "rb" );
	if (!f) return false;
	char magic[3] = { 0 };
	if (std::fscanf( f, "%2s", magic ) != 1 || std::strcmp( magic, "P3" ) != 0) { std::fclose( f ); return false; }
	if (std::fscanf( f, "%d %d %d", &w, &h, &maxv ) != 3) { std::fclose( f ); return false; }
	if (w <= 0 || h <= 0 || maxv <= 0) { std::fclose( f ); return false; }
	pixels.resize( (size_t)w * h * 3 );
	int v;
	for (size_t i = 0; i < pixels.size(); i++)
	{
		if (std::fscanf( f, "%d", &v ) != 1 || v < 0 || v > maxv) { std::fclose( f ); return false; }
		pixels[i] = (unsigned char)v;
	}
	// No trailing junk beyond whitespace is required, but the file must be fully readable.
	std::fclose( f );
	return true;
}

static int CasePipelineFile()
{
	int w = 0, h = 0, maxv = 0;
	std::vector<unsigned char> px;
	TASK_CHECK( ParsePPM( ".task-build/mixed.ppm", w, h, maxv, px ) );
	TASK_CHECK( w >= 32 && h >= 32 );
	TASK_CHECK( maxv == 255 );
	TASK_CHECK( px.size() == (size_t)w * h * 3 );

	// The rendered scene must have actually used the mixed-precision scene:
	// background, lit receiver, shadowed receiver, and at least two of the
	// tinted foreground quads should each own a meaningful number of pixels.
	struct Counter { unsigned char r, g, b; int count; bool found; };
	const unsigned char expected[][3] = {
		{ 13, 18, 31 },		// background (0.05, 0.07, 0.12)
		{ 179, 168, 153 },	// lit receiver (0.70, 0.66, 0.60)
		{ 41, 31, 26 },		// shadowed receiver (0.16, 0.12, 0.10)
		{ 255, 184, 89 },	// warm quad (1.0, 0.72, 0.35)
		{ 115, 204, 255 },	// cool quad (0.45, 0.80, 1.0)
		{ 255, 115, 140 }	// red quad (1.0, 0.45, 0.55)
	};
	Counter counts[6] = {};
	for (int i = 0; i < 6; i++) counts[i].r = expected[i][0], counts[i].g = expected[i][1], counts[i].b = expected[i][2];
	for (size_t i = 0; i < px.size(); i += 3)
		for (int k = 0; k < 6; k++)
			if ((px[i] == counts[k].r && px[i + 1] == counts[k].g && px[i + 2] == counts[k].b) ||
				// allow one LSB of variation from the byte conversion
				(std::abs( (int)px[i] - (int)counts[k].r ) <= 1 && std::abs( (int)px[i + 1] - (int)counts[k].g ) <= 1 &&
				 std::abs( (int)px[i + 2] - (int)counts[k].b ) <= 1))
			{
				counts[k].count++; counts[k].found = true;
			}
	for (int k = 0; k < 6; k++)
	{
		TASK_CHECK( counts[k].found );
		TASK_CHECK( counts[k].count >= ( k == 0 ? w * h / 4 : 4 ) );
	}
	// The shadow and the lit floor must both be visible (finite shadow rays and
	// the mixed scene both really took part in the render).
	TASK_CHECK( counts[1].count > 0 && counts[2].count > 0 );
	TASK_CHECK( counts[3].count > 0 && counts[4].count > 0 && counts[5].count > 0 );
	// Instance ordering/masks: the red quad (instance 3, mask 0x00FF) must
	// appear only where its mask allows, i.e. somewhere in the image.
	TASK_CHECK( counts[5].count >= 4 );
	return 0;
}

static int CasePipelineDirectSceneConsistency()
{
	// Independently reproduce the preview render (same scene, camera and
	// shading), then compare the actual PPM pixels against this re-render.
	// This guards the file's content against a stale or unrelated image.
	const double FAR = (double)( 1ull << 40 );
	const double FOCAL = 5.33;
	const bvhdbl3 EYE( FAR, 0.0, 0.0 );
	const bvhdbl3 LIGHT( FAR, 0.8, 0.0 );
	Mesh mesh = QuadMesh();
	// The preview mesh is a two-triangle quad; the test mesh is a single
	// triangle. Use the same two-triangle quad here.
	bvhvec4 verts[6] = {
		bvhvec4( -1, -1, 0, 0 ), bvhvec4( 1, -1, 0, 0 ), bvhvec4( 1, 1, 0, 0 ),
		bvhvec4( -1, -1, 0, 0 ), bvhvec4( 1, 1, 0, 0 ), bvhvec4( -1, 1, 0, 0 )
	};
	BVH blas;
	blas.Build( verts, 2 );
	auto screen = [&]( double sx, double sy, double depth, double half )
	{
		bvhdblmat4 m;
		m[0] = half, m[5] = half;
		m[3] = FAR + sx * depth / FOCAL, m[7] = sy * depth / FOCAL, m[11] = depth;
		return m;
	};
	MixedInstance instances[4];
	for (int i = 0; i < 4; i++) instances[i].blas = &blas;
	instances[0].transform = screen( 0.0, 0.0, 40.0, 0.8 * 40.0 / FOCAL );
	instances[0].mask = 0xFFFF;
	instances[1].transform = screen( 0.0, 0.0, 10.0, 0.30 * 10.0 / FOCAL );
	instances[1].mask = 0xFFFF;
	instances[2].transform = screen( -0.5, 0.42, 14.0, 0.20 * 14.0 / FOCAL );
	instances[2].mask = 0xFF00;
	instances[3].transform = screen( 0.5, -0.42, 12.0, 0.18 * 12.0 / FOCAL );
	instances[3].mask = 0x00FF;
	MixedBVH scene;
	scene.Build( instances, 4 );
	const int W = 64, H = 64;
	int w, h, maxv;
	std::vector<unsigned char> px;
	TASK_CHECK( ParsePPM( ".task-build/mixed.ppm", w, h, maxv, px ) );
	TASK_CHECK( w == W && h == H );
	int mismatches = 0, compared = 0;
	for (int y = 0; y < H; y += 4) for (int x = 0; x < W; x += 4)
	{
		const double pxd = ( (double)x + 0.5 ) / W * 2.0 - 1.0;
		const double pyd = ( (double)y + 0.5 ) / H * 2.0 - 1.0;
		RayEx ray( EYE, bvhdbl3( pxd, pyd, FOCAL ), 1e6, 0xFFFF );
		scene.Intersect( ray );
		double r = 0.05, g = 0.07, b = 0.12;
		if (ray.hit.t < 1e6)
		{
			const bvhdbl3 world = ray.O + ray.hit.t * ray.D;
			bvhdbl3 toLight = LIGHT - world;
			const double dist = tinybvh_length( toLight );
			toLight = toLight * ( 1.0 / dist );
			const bool lit = !scene.IsOccluded( RayEx( world + toLight * 1e-4, toLight, dist - 2e-4, 0xFFFF ) );
			if (ray.hit.inst == 0)
			{
				if (lit) r = 0.70, g = 0.66, b = 0.60; else r = 0.16, g = 0.12, b = 0.10;
			}
			else
			{
				static const double tint[4][3] = {
					{ 1.0, 0.72, 0.35 }, { 0.45, 0.80, 1.0 }, { 1.0, 0.45, 0.55 } };
				r = tint[ray.hit.inst - 1][0], g = tint[ray.hit.inst - 1][1], b = tint[ray.hit.inst - 1][2];
			}
		}
		const unsigned char exp[3] = {
			(unsigned char)( r * 255.0 + 0.5 ), (unsigned char)( g * 255.0 + 0.5 ), (unsigned char)( b * 255.0 + 0.5 ) };
		const size_t at = ( (size_t)y * W + x ) * 3;
		for (int k = 0; k < 3; k++) if (std::abs( (int)px[at + k] - (int)exp[k] ) > 1) mismatches++;
		compared++;
	}
	TASK_CHECK( compared >= 100 );
	TASK_CHECK( mismatches == 0 );

	// The centre ray hits the nearest small quad (instance 1) at a finite
	// distance, i.e. the actual mixed scene really is traversed.
	RayEx probe( EYE, bvhdbl3( 0.0, 0.0, FOCAL ), 1e300, 0xFFFF );
	scene.Intersect( probe );
	TASK_CHECK( probe.hit.t < 1e300 && probe.hit.inst == 1u );
	return 0;
}

// ---------------------------------------------------------------------------
// Case registration.
// ---------------------------------------------------------------------------

static const task_case g_cases[] = {
	{ "precision", "far_coordinate_reference", &CaseFarCoordinateReference },
	{ "precision", "far_coordinates_and_instances", &CaseFarCoordinatesAndInstances },
	{ "precision", "non_unit_direction", &CaseNonUnitDirection },
	{ "precision", "finite_shadow_window", &CaseFiniteShadowWindow },
	{ "precision", "axis_parallel_signed_zero", &CaseAxisParallelSignedZero },
	{ "precision", "indexed_stride", &CaseIndexedStride },
	{ "precision", "masks", &CaseMasks },
	{ "precision", "non_commutative_affine", &CaseNonCommutativeAffine },
	{ "precision", "ray_state_preserved", &CaseRayStatePreserved },
	{ "refresh", "refit_moving_instances", &CaseRefitMovingInstances },
	{ "refresh", "refit_deformed_mesh_and_mask", &CaseRefitDeformedMeshAndMask },
	{ "pipeline", "ppm_file", &CasePipelineFile },
	{ "pipeline", "direct_scene_consistency", &CasePipelineDirectSceneConsistency }
};

const task_case task_cases[] = {
	g_cases[0], g_cases[1], g_cases[2], g_cases[3], g_cases[4], g_cases[5],
	g_cases[6], g_cases[7], g_cases[8], g_cases[9], g_cases[10], g_cases[11],
	g_cases[12]
};
const size_t task_case_count = sizeof( task_cases ) / sizeof( task_cases[0] );
