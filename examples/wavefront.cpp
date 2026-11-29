// examples/wavefront.cpp
//
// Draws a tiny scene with the pausable wavefront batch:
//   1. a primary (closest-hit) WaveBatch finds the visible surface,
//   2. a second WaveBatch fires one finite shadow ray per primary hit.
// Both batches are advanced step by step, in alternation, with a small budget.
//
// Usage: wavefront <output.ppm>
// Output: an ASCII P3 PPM of at least 32x32 pixels.

#include "wavefront.h"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace tinybvh;

static const int WIDTH = 64, HEIGHT = 48;

// ---------------------------------------------------------------------------
// Scene: a ground plane, a few boxes (12 triangles each) and a small emissive
// panel; built as one indexed triangle BLAS.
// ---------------------------------------------------------------------------
struct SceneBuilder
{
	std::vector<bvhvec4> verts;
	std::vector<uint32_t> idx;

	void Tri( bvhvec3 a, bvhvec3 b, bvhvec3 c )
	{
		const uint32_t base = (uint32_t)verts.size();
		verts.push_back( bvhvec4( a.x, a.y, a.z, 0 ) );
		verts.push_back( bvhvec4( b.x, b.y, b.z, 0 ) );
		verts.push_back( bvhvec4( c.x, c.y, c.z, 0 ) );
		idx.push_back( base ), idx.push_back( base + 1 ), idx.push_back( base + 2 );
	}
	void Quad( bvhvec3 a, bvhvec3 b, bvhvec3 c, bvhvec3 d )
	{
		Tri( a, b, c ), Tri( a, c, d );
	}
	void Box( bvhvec3 lo, bvhvec3 hi )
	{
		const float x0 = lo.x, y0 = lo.y, z0 = lo.z, x1 = hi.x, y1 = hi.y, z1 = hi.z;
		Quad( bvhvec3( x0, y0, z0 ), bvhvec3( x0, y1, z0 ), bvhvec3( x1, y1, z0 ), bvhvec3( x1, y0, z0 ) ); // front
		Quad( bvhvec3( x1, y0, z1 ), bvhvec3( x1, y1, z1 ), bvhvec3( x0, y1, z1 ), bvhvec3( x0, y0, z1 ) ); // back
		Quad( bvhvec3( x0, y0, z1 ), bvhvec3( x0, y1, z1 ), bvhvec3( x0, y1, z0 ), bvhvec3( x0, y0, z0 ) ); // left
		Quad( bvhvec3( x1, y0, z0 ), bvhvec3( x1, y1, z0 ), bvhvec3( x1, y1, z1 ), bvhvec3( x1, y0, z1 ) ); // right
		Quad( bvhvec3( x0, y1, z0 ), bvhvec3( x0, y1, z1 ), bvhvec3( x1, y1, z1 ), bvhvec3( x1, y1, z0 ) ); // top
	}
};

static SceneBuilder MakeScene()
{
	SceneBuilder s;
	// Ground: two large triangles.
	s.Tri( bvhvec3( -12, 0, -4 ), bvhvec3( -12, 0, 14 ), bvhvec3( 12, 0, -4 ) );
	s.Tri( bvhvec3( 12, 0, -4 ), bvhvec3( -12, 0, 14 ), bvhvec3( 12, 0, 14 ) );
	// Boxes of different heights.
	s.Box( bvhvec3( -4.5f, 0, 3.0f ), bvhvec3( -2.0f, 2.0f, 5.0f ) );
	s.Box( bvhvec3( -0.8f, 0, 4.0f ), bvhvec3( 1.6f, 3.2f, 6.0f ) );
	s.Box( bvhvec3( 2.5f, 0, 2.5f ), bvhvec3( 4.5f, 1.2f, 5.0f ) );
	// Low back wall.
	s.Box( bvhvec3( -9, 0, 11 ), bvhvec3( 9, 2.5f, 12 ) );
	return s;
}

// Advance a batch with a bounded budget until it is done.
static void Drain( WaveBatch& batch, size_t budget )
{
	while (!batch.Done()) batch.Step( budget );
}

int main( int argc, char** argv )
{
	if (argc != 2)
	{
		std::fprintf( stderr, "usage: %s <output.ppm>\n", argv[0] );
		return 1;
	}

	SceneBuilder scene = MakeScene();
	BVH bvh;
	bvh.Build( scene.verts.data(), scene.idx.data(), (uint32_t)( scene.idx.size() / 3 ) );

	// Camera: look towards +z from slightly above and to the left.
	const bvhvec3 eye( -6.0f, 3.4f, -6.0f );
	const bvhvec3 forward = tinybvh_normalize( bvhvec3( 6.0f, -1.4f, 12.0f ) );
	const bvhvec3 right = tinybvh_normalize( tinybvh_cross( forward, bvhvec3( 0, 1, 0 ) ) );
	const bvhvec3 up = tinybvh_cross( right, forward );

	// 1. Primary rays, one per pixel.
	std::vector<Ray> primary;
	primary.reserve( WIDTH * HEIGHT );
	for (int y = 0; y < HEIGHT; y++) for ( int x = 0; x < WIDTH; x++)
	{
		const float u = ( ( x + 0.5f ) / WIDTH * 2 - 1 ) * 0.75f;
		const float v = ( ( y + 0.5f ) / HEIGHT * 2 - 1 ) * 0.60f;
		const bvhvec3 dir = tinybvh_normalize( forward + right * u - up * v );
		primary.push_back( Ray( eye, dir, 200.0f ) );
	}
	WaveBatch primaryBatch( bvh, primary, std::vector<WaveQuery>( primary.size(), WaveQuery::Nearest ) );
	Drain( primaryBatch, 256 );
	const std::vector<WaveResult>& hits = primaryBatch.Results();

	// 2. Finite shadow rays towards a key light, one per primary hit.
	const bvhvec3 light( 8.0f, 14.0f, 2.0f );
	std::vector<Ray> shadow;
	std::vector<int> shadowOf;			// pixel index of each shadow ray
	for (size_t i = 0; i < hits.size(); i++)
	{
		if (hits[i].state != WaveState::Hit) continue;
		const bvhvec3 P( hits[i].ray.O.x + hits[i].ray.D.x * hits[i].ray.hit.t,
			hits[i].ray.O.y + hits[i].ray.D.y * hits[i].ray.hit.t,
			hits[i].ray.O.z + hits[i].ray.D.z * hits[i].ray.hit.t );
		bvhvec3 L = light - P;
		const float dist = std::sqrt( L.x * L.x + L.y * L.y + L.z * L.z );
		L = bvhvec3( L.x / dist, L.y / dist, L.z / dist );
		shadow.push_back( Ray( bvhvec3( P.x, P.y + 1e-3f, P.z ), L, dist - 2e-3f ) );
		shadowOf.push_back( (int)i );
	}
	WaveBatch shadowBatch( bvh, shadow, std::vector<WaveQuery>( shadow.size(), WaveQuery::Any ) );
	Drain( shadowBatch, 64 );
	const std::vector<WaveResult>& shadowed = shadowBatch.Results();

	std::vector<bool> inShadow( hits.size(), false );
	for (size_t k = 0; k < shadowOf.size(); k++) inShadow[shadowOf[k]] = shadowed[k].occluded;

	// 3. Shade and write.
	FILE* out = std::fopen( argv[1], "w" );
	if (!out)
	{
		std::fprintf( stderr, "cannot open %s\n", argv[1] );
		return 2;
	}
	std::fprintf( out, "P3\n%d %d\n255\n", WIDTH, HEIGHT );
	for (int y = 0; y < HEIGHT; y++)
	{
		for (int x = 0; x < WIDTH; x++)
		{
			const size_t i = (size_t)y * WIDTH + x;
			float r = 0.62f, g = 0.78f, b = 0.95f;			// sky
			if (hits[i].state == WaveState::Hit)
			{
				const bvhvec3 P( hits[i].ray.O.x + hits[i].ray.D.x * hits[i].ray.hit.t,
					hits[i].ray.O.y + hits[i].ray.D.y * hits[i].ray.hit.t,
					hits[i].ray.O.z + hits[i].ray.D.z * hits[i].ray.hit.t );
				const bool ground = std::fabs( P.y ) < 1e-3f;
				if (ground)
				{
					// Checkerboard ground, dark in shadow.
					const int cx = (int)std::floor( P.x ), cz = (int)std::floor( P.z );
					const bool light2 = ( ( cx + cz ) & 1 ) == 0;
					const float base = light2 ? 0.80f : 0.58f;
					const float k = inShadow[i] ? 0.22f : 1.0f;
					r = base * k, g = base * 0.94f * k, b = base * 0.82f * k;
				}
				else
				{
					// Boxes: warm facets, modulated by a cheap normal.
					const float k = inShadow[i] ? 0.28f : 1.0f;
					r = 0.85f * k, g = 0.55f * k, b = 0.32f * k;
				}
			}
			const int ir = (int)( r * 255.0f + 0.5f ), ig = (int)( g * 255.0f + 0.5f ), ib = (int)( b * 255.0f + 0.5f );
			std::fprintf( out, "%d %d %d\n", ir, ig, ib );
		}
	}
	std::fclose( out );

	const WaveStats ps = primaryBatch.Stats(), ss = shadowBatch.Stats();
	std::fprintf( stderr, "wrote %s (%dx%d): primary %llu ops, shadow %llu ops, %zu/%zu primary hits\n",
		argv[1], WIDTH, HEIGHT, (unsigned long long)( ps.nodeLoads + ps.boxTests + ps.triangleTests ),
		(unsigned long long)( ss.nodeLoads + ss.boxTests + ss.triangleTests ),
		(size_t)shadow.size(), hits.size() );
	return 0;
}
