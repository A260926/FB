// Mixed-precision instancing preview.
//
// Builds one float triangle mesh BLAS (a quad, two triangles) and instances it
// at very distant world positions through a MixedBVH: double top-level tree,
// double instance transforms, and the original float BLAS. Primary rays and
// finite shadow rays are traced in world-space double precision. Usage:
//   mixed_preview <output.ppm>
//
// It intentionally never defines TINYBVH_IMPLEMENTATION: TinyBVH itself and
// tiny_bvh_mixed.cpp are linked in as production objects.

#include "tiny_bvh_mixed.h"
#include <cmath>
#include <cstdio>
#include <vector>

using namespace tinybvh;

namespace preview_scene
{
	// Image size. Kept here so the test can parse/validate the actual file.
	static const int W = 64, H = 64;
	// Distant base of the scene; comfortably outside float's unit-spaced range
	// at this scale, which is the point of the preview.
	static const double FAR = (double)( 1ull << 40 );
	static const bvhdbl3 EYE( FAR, 0.0, 0.0 );
	static const bvhdbl3 LIGHT( FAR, 0.8, 0.0 );
	// Camera-plane scale: screen coordinate 1 matches world offset z / FOCAL.
	static const double FOCAL = 5.33;

	// The shared float mesh: a quad built from two triangles, spanning [-1,1]
	// in x and y at z = 0, in local space.
	static void BuildMesh( BVH& blas, bvhvec4* verts )
	{
		verts[0] = bvhvec4( -1, -1, 0, 0 );
		verts[1] = bvhvec4( 1, -1, 0, 0 );
		verts[2] = bvhvec4( 1, 1, 0, 0 );
		verts[3] = bvhvec4( -1, -1, 0, 0 );
		verts[4] = bvhvec4( 1, 1, 0, 0 );
		verts[5] = bvhvec4( -1, 1, 0, 0 );
		blas.Build( verts, 2 );
	}

	// A double affine transform: scale (sx, sy), then translate (tx, ty, tz).
	static bvhdblmat4 Affine( double sx, double sy, double tx, double ty, double tz )
	{
		bvhdblmat4 m;
		m[0] = sx, m[5] = sy;
		m[3] = tx, m[7] = ty, m[11] = tz;
		return m;
	}

	// Place a quad of half extent 'half' (world units at its own depth) so that
	// it appears centred at screen (sx, sy).
	static bvhdblmat4 ScreenQuad( double sx, double sy, double depth, double half )
	{
		return Affine( half, half, FAR + sx * depth / FOCAL, sy * depth / FOCAL, depth );
	}

	// Fill 'instances' (and 'blas') with the preview scene.
	static void BuildScene( BVH& blas, bvhvec4* verts, MixedInstance* instances )
	{
		BuildMesh( blas, verts );
		for (int i = 0; i < 4; i++) instances[i].blas = &blas;	// one shared float mesh
		// A large receiver at depth 40: 5x wider than the camera frustum, so
		// the image still has visible background at the corners.
		instances[0].transform = ScreenQuad( 0.0, 0.0, 40.0, 0.8 * 40.0 / FOCAL );
		instances[0].mask = 0xFFFF;
		// Three small quads in front of it; they cast shadows onto the receiver.
		instances[1].transform = ScreenQuad( 0.0, 0.0, 10.0, 0.30 * 10.0 / FOCAL );
		instances[1].mask = 0xFFFF;
		instances[2].transform = ScreenQuad( -0.5, 0.42, 14.0, 0.20 * 14.0 / FOCAL );
		instances[2].mask = 0xFF00;
		instances[3].transform = ScreenQuad( 0.5, -0.42, 12.0, 0.18 * 12.0 / FOCAL );
		instances[3].mask = 0x00FF;
	}

	// Shading of the preview pixel, given a primary ray and its scene hit.
	// Values are float RGB in [0,1].
	static void Shade( const MixedBVH& scene, const RayEx& ray, double* rgb )
	{
		rgb[0] = 0.05, rgb[1] = 0.07, rgb[2] = 0.12;	// background
		if (ray.hit.t >= 1e6) return;
		const bvhdbl3 world = ray.O + ray.hit.t * ray.D;	// exact world hit: O + t D
		bvhdbl3 toLight = LIGHT - world;
		const double dist = tinybvh_length( toLight );
		toLight = toLight * ( 1.0 / dist );
		const RayEx shadow( world + toLight * 1e-4, toLight, dist - 2e-4, 0xFFFF );
		const bool lit = !scene.IsOccluded( shadow );
		if (ray.hit.inst == 0) // receiver: grey floor
		{
			if (lit) rgb[0] = 0.70, rgb[1] = 0.66, rgb[2] = 0.60;
			else rgb[0] = 0.16, rgb[1] = 0.12, rgb[2] = 0.10;	// shadowed
		}
		else // small quads, tinted
		{
			static const double tint[4][3] = {
				{ 1.0, 0.72, 0.35 },	// instance 1: warm
				{ 0.45, 0.80, 1.0 },	// instance 2: cool
				{ 1.0, 0.45, 0.55 }		// instance 3: red
			};
			rgb[0] = tint[ray.hit.inst - 1][0], rgb[1] = tint[ray.hit.inst - 1][1], rgb[2] = tint[ray.hit.inst - 1][2];
		}
	}
}

int main( int argc, char** argv )
{
	using namespace preview_scene;
	if (argc < 2)
	{
		std::fprintf( stderr, "usage: %s <output.ppm>\n", argv[0] );
		return 1;
	}
	bvhvec4 verts[6];
	BVH blas;
	MixedInstance instances[4];
	BuildScene( blas, verts, instances );
	MixedBVH scene;
	scene.Build( instances, 4 );

	std::vector<unsigned char> image( (size_t)W * H * 3 );
	for (int y = 0; y < H; y++) for (int x = 0; x < W; x++)
	{
		const double px = ( (double)x + 0.5 ) / W * 2.0 - 1.0;
		const double py = ( (double)y + 0.5 ) / H * 2.0 - 1.0;
		RayEx ray( EYE, bvhdbl3( px, py, FOCAL ), 1e6, 0xFFFF );
		scene.Intersect( ray );
		double rgb[3];
		Shade( scene, ray, rgb );
		unsigned char* p = &image[( (size_t)y * W + x ) * 3];
		p[0] = (unsigned char)( std::fmin( 1.0, rgb[0] ) * 255.0 + 0.5 );
		p[1] = (unsigned char)( std::fmin( 1.0, rgb[1] ) * 255.0 + 0.5 );
		p[2] = (unsigned char)( std::fmin( 1.0, rgb[2] ) * 255.0 + 0.5 );
	}

	std::FILE* f = std::fopen( argv[1], "wb" );
	if (!f)
	{
		std::fprintf( stderr, "cannot open %s\n", argv[1] );
		return 1;
	}
	std::fprintf( f, "P3\n%d %d\n255\n", W, H );
	for (int y = 0; y < H; y++) for (int x = 0; x < W; x++)
	{
		const unsigned char* p = &image[( (size_t)y * W + x ) * 3];
		std::fprintf( f, "%d %d %d\n", p[0], p[1], p[2] );
	}
	std::fclose( f );
	std::fprintf( stderr, "wrote %s (%dx%d)\n", argv[1], W, H );
	return 0;
}
