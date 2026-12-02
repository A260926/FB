// cyCodeBase by Cem Yuksel
// [www.cemyuksel.com]
//-------------------------------------------------------------------------------
//! \file   cyLightingGrid.h
//! \author Cem Yuksel
//!
//! \brief  Implementation of the Lighting Grid Hierarchy method.
//!
//! This file includes an implementation of the Lighting Grid Hierarchy
//! method for efficiently handling many lights.
//!
//! The Lighting Grid Hierarchy method was originally designed for explosion
//! rendering, but it can be used for general purpose lighting computations
//! involving a large number of (point) lights. It is particularly effective
//! when shadows can be precomputed.
//!
//! More details can be found in the original publication:
//!
//! Can Yuksel and Cem Yuksel. 2017. Lighting Grid Hierarchy for
//! Self-illuminating Explosions. ACM Transactions on Graphics
//! (Proceedings of SIGGRAPH 2017) 36, 4, Article 110 (July 2017).
//! http://www.cemyuksel.com/research/lgh/
//!
//-------------------------------------------------------------------------------
//
// Copyright (c) 2016, Cem Yuksel <cem@cemyuksel.com>
// All rights reserved.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
//
//-------------------------------------------------------------------------------

#ifndef _CY_LIGHTING_GRID_H_INCLUDED_
#define _CY_LIGHTING_GRID_H_INCLUDED_

//-------------------------------------------------------------------------------

#include "cyVector.h"
#include "cyIVector.h"
#include "cyColor.h"
#include "cyPointCloud.h"
#include <random>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <cstdint>
#include <cmath>

//-------------------------------------------------------------------------------
namespace cy {
//-------------------------------------------------------------------------------

//! Symmetric 3x3 covariance matrix stored in row-major order.
struct Cov3f
{
	float m[3][3];
	Cov3f() { Set(0.0f); }
	explicit Cov3f( float v ) { Set(v); }
	void Set( float v )
	{
		for ( int i=0; i<3; i++ )
			for ( int j=0; j<3; j++ ) m[i][j] = v;
	}
	void AddOuter( const Vec3f &v, float w ) //!< Adds w * v v^T
	{
		for ( int i=0; i<3; i++ )
			for ( int j=0; j<3; j++ ) m[i][j] += w * v[i] * v[j];
	}
	Cov3f& operator += ( const Cov3f &c )
	{
		for ( int i=0; i<3; i++ )
			for ( int j=0; j<3; j++ ) m[i][j] += c.m[i][j];
		return *this;
	}
};

//-------------------------------------------------------------------------------

//! An implementation of the Lighting Grid Hierarchy method.
//!
//! Can Yuksel and Cem Yuksel. 2017. Lighting Grid Hierarchy for
//! Self-illuminating Explosions. ACM Transactions on Graphics
//! (Proceedings of SIGGRAPH 2017) 36, 4, Article 110 (July 2017).
//! http://www.cemyuksel.com/research/lgh/
//!
//! This class builds the Lighting Grid Hierarchy and uses it for lighting.
//!
//! In addition to the original stochastic sampling, each aggregated node
//! stores a weighted mean position and a full 3D position covariance.
//! The weighted Welford merge used during construction includes both the
//! internal covariance of each child and the offset of the child mean from
//! the merged mean, so collinear lights (a rank-1 distribution) keep their
//! samples on the line. A seeded, stateless sampling API produces identical
//! samples for identical positions, node identifiers, and seeds, independent
//! of the order or history of previous calls.

class LightingGridHierarchy
{
public:
	LightingGridHierarchy() : levels(nullptr), numLevels(0), cellSize(0), gridCorner(0,0,0) {}	//!< Constructor
	virtual ~LightingGridHierarchy() { Clear(); }							//!< Destructor

	int   GetNumLevels() const { return numLevels; }	//!< Returns the number of levels in the hierarchy.
	float GetCellSize () const { return cellSize; }		//!< Returns the size of a cell in the lowest (finest) level of the hierarchy.
	int   GetLightCount( int level ) const { return levels[level].pointCount; }	//!< Returns the number of nodes stored at the given level.
	const Vec3f& GetLightPos   ( int level, int i  ) const { return levels[level].positions[i]; }						//!< Returns the i^th light position at the given level. Note that this is not the position of the light with index i.
	int GetLightIndex( int level, int i ) const { (void) level; return i; }					//!< Returns the stable node-order index of the i^th node at the given level (the k-d tree reordering is hidden).
	const Color& GetLightIntens( int level, int ix ) const { return levels[level].colors[ix]; }								//!< Returns the intensity of the light with index ix at the given level.
	const Vec3f& GetLightPosDev( int level, int ix ) const
	{
		static const Vec3f zero(0,0,0);
		return level > 0 ? levels[level].pDev[ix] : zero;
	}	//!< Returns the position variation of the light with index ix at the given level.

	//! Returns the full 3x3 position covariance of the given aggregated node.
	//! Level 0 (original lights) has zero covariance.
	const Cov3f& GetLightCovariance( int level, int i ) const { return levels[level].cov[i]; }

	//! Returns the stable identifier of the node at the given level.
	//! The identifier is derived from the node's grid coordinates, so it does
	//! not depend on the k-d tree ordering or on previous calls.
	uint64_t GetLightNodeId( int level, int i ) const { return levels[level].nodeId[i]; }

	//! Returns the grid cell size at the given hierarchy level (level 0 uses the finest cell size).
	float GetLevelCellSize( int level ) const { return cellSize * float( 1u << ( level > 0 ? level-1 : 0 ) ); }

	//! Returns the origin corner of the hierarchy grid.
	const Vec3f& GetGridCorner() const { return gridCorner; }

	void Clear()
	{
		if ( levels ) delete [] levels;
		levels = nullptr;
		numLevels = 0;
	}

	//! Builds the Lighting Grid Hierarchy for the given point light positions and intensities using the given parameters.
	//! This method builds the hierarchy using the given cellSize as the size of the lowest (finest) level grid cells.
	bool Build( const Vec3f *lightPos,			//!< Light positions.
	            const Color *lightIntensities, 	//!< Light intensities.
	            int          numLights, 		//!< Number of lights.
	            int          minLevelLights,	//!< The minimum number of lights permitted for the highest (coarsest) level of the hierarchy. The build stops if a higher (coarser) level would have fewer lights.
	            float        _cellSize,			//!< The size of a grid cell in the lowest (finest) level of the hierarchy.
	            int          highestLevel		//!< The highest level permitted, where level 0 contains the original lights.
	          )
	{
		return DoBuild( lightPos, lightIntensities, numLights, 0, minLevelLights, _cellSize, highestLevel );
	}

	//! Builds the Lighting Grid Hierarchy for the given point light positions and intensities using the given parameters.
	//! This method automatically determines the grid cell size based on the bounding box of the light positions.
	bool Build( const Vec3f *lightPos,				//!< Light positions.
	            const Color *lightIntensities, 		//!< Light intensities.
	            int          numLights, 			//!< Number of lights.
	            int          minLevelLights, 		//!< The minimum number of lights permitted for the highest (coarsest) level of the hierarchy. The build stops if a higher (coarser) level would have fewer lights.
	            float        autoFitScale = 1.01f	//!< Extends the bounding box of the light positions using the given scale. This value must be 1 or greater. A value slightly greater than 1 often provides a good fit for the grid.
	          )
	{
		return DoBuild( lightPos, lightIntensities, numLights, autoFitScale, minLevelLights );
	}

	//! Computes the illumination at the given position using the given accuracy parameter alpha.
	template <typename LightingFunction>
	void Light( const Vec3f      &pos,				//!< The position where the lighting will be evaluated.
	            float            alpha,				//!< The accuracy parameter. It should be 1 or greater. Larger values produce more accurate results with substantially more computation.
	            LightingFunction lightingFunction	//!< This function is called for each light used for lighting computation. It should be in the form void LightingFunction(int level, int light_id, const Vec3f &light_position, const Color &light_intensity).
	          )
	{
		Traverse( pos, alpha, [&]( int level, int i, const Vec3f &p, const Color &c )
		{
			lightingFunction( level, i, p, c );
		} );
	}

	//! Computes the illumination at the given position using the given accuracy parameter alpha.
	//! This method provides stochastic sampling by randomly changing the given light position when calling the lighting function.
	//! The random sequence is drawn from a thread-local generator, matching the original cyCodeBase behavior.
	template <typename LightingFunction>
	void Light( const Vec3f      &pos,						//!< The position where the lighting will be evaluated.
	            float            alpha,						//!< The accuracy parameter. It should be 1 or greater. Larger values produce more accurate results with substantially more computation.
	            int              stochasticShadowSamples,   //!< When this parameter is zero, the given lightingFunction is called once per light, using the position of the light. Otherwise, it is called as many times as this parameter specifies, using random positions around each light position.
	            LightingFunction lightingFunction			//!< This function is called for each light used for lighting computation. It should be in the form void LightingFunction(int level, int light_id, const Vec3f &light_position, const Color &light_intensity).
	          )
	{
		Traverse( pos, alpha, [&]( int level, int i, const Vec3f &p, Color c )
		{
			if ( stochasticShadowSamples > 0 ) {
				Color cc = c / (float) stochasticShadowSamples;
				for ( int j=0; j<stochasticShadowSamples; j++ ) {
					Vec3f pj = p + RandomPos() * levels[level].pDev[i];
					lightingFunction( level, i, pj, cc );
				}
			} else {
				lightingFunction( level, i, p, c );
			}
		} );
	}

	//! Computes the illumination at the given position with reproducible stochastic sampling.
	//!
	//! For every aggregated node (level > 0) the node is evaluated stochasticShadowSamples
	//! times at positions drawn from a stateless, low-discrepancy sequence seeded by the
	//! explicit seed and the stable node identifier. The sequence never depends on when or
	//! in which order the method is called: identical inputs always produce identical samples,
	//! so a preview and an off-line render agree sample-for-sample.
	//!
	//! The RGB contribution assigned to a node by the original distance-based transition is
	//! split exactly among its samples: the sum of the sample intensities equals the
	//! distance-weighted node contribution bit-for-bit.
	template <typename LightingFunction>
	void Light( const Vec3f      &pos,						//!< The position where the lighting will be evaluated.
	            float            alpha,						//!< The accuracy parameter. It should be 1 or greater. Larger values produce more accurate results with substantially more computation.
	            int              stochasticShadowSamples,   //!< Number of reproducible samples per aggregated node. When zero or negative, each node is evaluated once at its mean position.
	            uint64_t         seed,						//!< Explicit sampling seed.
	            LightingFunction lightingFunction			//!< Callback in the form void LightingFunction(int level, int light_id, const Vec3f &light_position, const Color &light_intensity).
	          ) const
	{
		Traverse( pos, alpha, [&]( int level, int i, const Vec3f &p, Color c )
		{
			if ( level == 0 || stochasticShadowSamples <= 0 ) {
				lightingFunction( level, i, p, c );
				return;
			}
			int n = stochasticShadowSamples;
			Color step = c / (float) n;
			for ( int j=0; j<n; j++ ) {
				Vec3f pj = p + SampleOffset( level, i, j, seed );
				// The last sample carries the remainder so that the sample intensities
				// reconstruct the node's distance-weighted contribution exactly.
				Color cj = ( j == n-1 ) ? ( c - step*(float)(n-1) ) : step;
				lightingFunction( level, i, pj, cj );
			}
		} );
	}

	//! Writes reproducible samples for a single node.
	//!
	//! The sample positions are drawn from the node's covariance distribution using the
	//! same stateless sequence as the seeded Light() method. The stored node intensity is
	//! split exactly among the samples. Level 0 nodes produce repeated copies of the exact
	//! light position. The results depend only on the node identity, the sample index, and
	//! the seed, never on the call order or previous calls.
	void GetLightSamples( int      level,				//!< Hierarchy level.
	                      int      i,					//!< Node index at the level (the compacted point index).
	                      int      numSamples,			//!< Number of samples to generate.
	                      uint64_t seed,				//!< Explicit sampling seed.
	                      Vec3f   *outPositions,		//!< Output sample positions, at least numSamples entries.
	                      Color   *outIntensities		//!< Output sample RGB contributions, at least numSamples entries.
	                    ) const
	{
		const Vec3f &p = levels[level].positions[i];
		const Color &c = levels[level].colors[i];
		int n = numSamples > 0 ? numSamples : 0;
		if ( n == 0 ) return;
		Color step = c / (float) n;
		for ( int j=0; j<n; j++ ) {
			outPositions[j] = ( level > 0 ) ? ( p + SampleOffset( level, i, j, seed ) ) : p;
			outIntensities[j] = ( j == n-1 ) ? ( c - step*(float)(n-1) ) : step;
		}
	}

private:
	struct Level {
		Level() : colors(nullptr), pDev(nullptr), cov(nullptr), eigVec(nullptr), eigSigma(nullptr), nodeId(nullptr), positions(nullptr), pointCount(0) {}
		~Level()
		{
			delete [] colors;
			delete [] pDev;
			delete [] cov;
			delete [] eigVec;
			delete [] eigSigma;
			delete [] nodeId;
			delete [] positions;
		}
		PointCloud<Vec3f,float,3,int> pc;
		Color    *colors;
		Vec3f    *pDev;		// per-axis position deviation for the original random shadow sampling API
		Cov3f    *cov;		// full 3x3 position covariance
		Vec3f    *eigVec;	// 3 eigenvectors per node, stored contiguously (sorted by descending eigenvalue)
		Vec3f    *eigSigma;	// standard deviations along the eigenvectors (non-negative square roots)
		uint64_t *nodeId;	// stable node identifier
		Vec3f    *positions;	// node-order mean positions, aligned with the arrays above
		int       pointCount;
	};
	Level *levels;
	int    numLevels;
	float  cellSize;
	Vec3f  gridCorner;

	//--- Stateless, deterministic random utilities -----------------------------

	static uint64_t SplitMix64( uint64_t x )
	{
		x += 0x9E3779B97F4A7C15ull;
		x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
		x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
		return x ^ (x >> 31);
	}

	// Scrambled radical inverse of i in the given (prime) base.
	// The digit permutation is derived from the scramble key, so different nodes
	// and seeds get uncorrelated sequences while the low-discrepancy property is kept.
	static double ScrambledRadicalInverse( uint64_t i, int base, uint32_t scramble )
	{
		uint32_t ma = SplitMix64( scramble ^ 0xA24BAED4963EE407ull );
		uint32_t mc = SplitMix64( scramble ^ 0x71F617D011F26A3Dull );
		uint32_t a = 1 + ma % (uint32_t)(base - 1);	// coprime to a prime base
		uint32_t c = mc % (uint32_t)base;
		double f = 1.0 / base;
		double result = 0.0;
		while ( i > 0 ) {
			uint32_t d = (uint32_t)( i % (uint64_t)base );
			i /= (uint64_t)base;
			d = ( a * d + c ) % (uint32_t)base;
			result += (double) d * f;
			f /= (double) base;
		}
		return result;
	}

	// Reproducible offset for sample j of the given node.
	// Depends only on (seed, stable node id, level, sample index).
	Vec3f SampleOffset( int level, int i, int j, uint64_t seed ) const
	{
		const Level &L = levels[level];
		uint64_t scramble = SplitMix64( seed ^ L.nodeId[i] ^ 0xD1B54A32D192ED03ull )
		                  ^ SplitMix64( (uint64_t)level * 0x9E3779B97F4A7C15ull + 0x2545F4914F6CDD1Dull );
		uint64_t idx = (uint64_t) j + 1;	// skip the zero point of the Halton sequence

		// Four stateless low-discrepancy uniforms, turned into three standard normals
		// through two Box-Muller transforms.
		static const int bases[4] = { 2, 3, 5, 7 };
		float u[4];
		for ( int k=0; k<4; k++ ) {
			double v = ScrambledRadicalInverse( idx, bases[k], (uint32_t) SplitMix64( scramble ^ (uint64_t)k * 0x9E3779B9u ) );
			if ( v < 1e-7 ) v = 1e-7;
			u[k] = (float) v;
		}
		float radius0 = sqrtf( -2.0f * logf(u[0]) );
		float theta0  = 2.0f * Pi<float>() * u[1];
		float radius1 = sqrtf( -2.0f * logf(u[2]) );
		float theta1  = 2.0f * Pi<float>() * u[3];
		float z0 = radius0 * cosf(theta0);
		float z1 = radius0 * sinf(theta0);
		float z2 = radius1 * cosf(theta1);
		float z[3] = { z0, z1, z2 };

		Vec3f offset(0,0,0);
		for ( int k=0; k<3; k++ ) offset += L.eigVec[i*3+k] * ( L.eigSigma[i][k] * z[k] );
		return offset;
	}

	//--- Original thread-local random sampling (kept for the legacy API) --------

	float RandomX()
	{
		static thread_local std::mt19937 generator;
		std::uniform_real_distribution<float> distribution;
		float x = distribution(generator);
		float y = distribution(generator);
		if ( y > (cosf(x*Pi<float>())+1)*0.5f ) x -= 1;
		return x;
	}

	Vec3f RandomPos()
	{
		Vec3f p;
		p.x = RandomX();
		p.y = RandomX();
		p.z = RandomX();
		return p;
	}

	//--- Hierarchy traversal sharing the original distance transition ----------

	template <typename EmitFunction>
	void Traverse( const Vec3f &pos, float alpha, EmitFunction emit ) const
	{
		if ( numLevels > 1 ) {

			// First level
			float r = alpha * cellSize;
			float rr = r * r;
			levels[0].pc.GetPoints( pos, r*2, [&](int slot, const Vec3f &p, float dist2, float &/*radius2*/) {
				int i = levels[0].pc.GetPointIndex(slot);	// k-d tree slot -> node order
				Color c = levels[0].colors[i];
				if ( dist2 > rr ) c *= 1 - (sqrtf(dist2)-r)/r;
				emit( 0, i, p, c );
			} );

			// Middle levels
			for ( int level=1; level<numLevels-1; level++ ) {
				float r_min = r;
				float rr_min = r * r;
				r *= 2;
				const Level &L = levels[level];
				L.pc.GetPoints( pos, r*2, [&](int slot, const Vec3f &p, float dist2, float &/*radius2*/) {
					if ( dist2 <= rr_min ) return;
					int i = L.pc.GetPointIndex(slot);	// k-d tree slot -> node order
					Color c = L.colors[i];
					float d = sqrtf(dist2);
					if ( d > r ) c *= 1 - (d-r)/r;
					else c *= (d-r_min)/r_min;
					emit( level, i, p, c );
				} );
			}

			// Last level, visited in node order so callbacks carry stable node indices.
			float r_min = r;
			float rr_min = r * r;
			r *= 2;
			rr = r * r;
			const Level &last = levels[numLevels-1];
			for ( int i=0; i<last.pointCount; i++ ) {
				const Vec3f &p = last.positions[i];
				float dist2 = (pos - p).LengthSquared();
				if ( dist2 <= rr_min ) continue;
				Color c = last.colors[i];
				if ( dist2 < rr ) c *= (sqrtf(dist2)-r_min)/r_min;
				emit( numLevels-1, i, p, c );
			}

		} else {
			// Single-level (a.k.a. brute-force)
			const Level &L = levels[0];
			for ( int i=0; i<L.pointCount; i++ ) {
				emit( 0, i, L.positions[i], L.colors[i] );
			}
		}
	}

	//--- Construction -----------------------------------------------------------

	// Weighted Welford accumulator: running weight, weighted mean, and the
	// unnormalized weighted scatter matrix M2. The covariance is M2 / weight.
	// Combining two accumulators uses the parallel Welford merge, which carries
	// both the child's internal scatter (M2) and the offset of its mean.
	struct Node {
		Node() : weight(0), mean(0,0,0), color(0,0,0), key(0), cx(0), cy(0), cz(0) {}
		float  weight;
		Vec3f  mean;
		Color  color;
		Cov3f  m2;		// unnormalized weighted scatter; covariance = m2 / weight
		uint64_t key;
		int    cx, cy, cz;

		void Combine( float w, const Vec3f &x, const Cov3f &childM2 )
		{
			if ( w <= 0.0f ) return;	// zero-intensity contributions do not participate
			if ( weight == 0.0f ) {
				weight = w;
				mean = x;
				m2 = childM2;	// a single point has zero scatter
				return;
			}
			float newWeight = weight + w;
			Vec3f delta = x - mean;
			mean += delta * ( w / newWeight );
			// Parallel weighted Welford on unnormalized scatter:
			// M2' = M2 + M2_child + (W w / W') delta delta^T
			m2.AddOuter( delta, weight * w / newWeight );
			m2 += childM2;
			weight = newWeight;
		}
	};

	static float LightWeight( const Color &c )
	{
		// Non-negative RGB intensity sum.
		return ( c.r > 0.0f ? c.r : 0.0f )
		     + ( c.g > 0.0f ? c.g : 0.0f )
		     + ( c.b > 0.0f ? c.b : 0.0f );
	}

	// Grid cell coordinates use 21 bits per axis in the packed key.
	static uint64_t PackCellKey( int x, int y, int z )
	{
		assert( x >= 0 && y >= 0 && z >= 0 && x < (1<<21) && y < (1<<21) && z < (1<<21) );
		return (uint64_t)(uint32_t)x
		     | ( (uint64_t)(uint32_t)y << 21 )
		     | ( (uint64_t)(uint32_t)z << 42 );
	}

	bool DoBuild( const Vec3f *lightPos, const Color *lightColor, int numLights, float autoFitScale, int minLevelLights, float _cellSize=0, int highestLevel=10 )
	{
		Clear();
		if ( numLights <= 0 || highestLevel <= 0 ) return false;

		// Compute the bounding box for the lightPos
		Vec3f boundMin = Vec3f(lightPos[0]);
		Vec3f boundMax = Vec3f(lightPos[0]);
		for ( int i=1; i<numLights; i++ ) {
			for ( int d=0; d<3; d++ ) {
				if ( boundMin[d] > lightPos[i][d] ) boundMin[d] = lightPos[i][d];
				if ( boundMax[d] < lightPos[i][d] ) boundMax[d] = lightPos[i][d];
			}
		}
		Vec3f boundDif = boundMax - boundMin;
		float boundDifMin = boundDif.Min();

		// Determine the actual highest level
		float highestCellSize;
		IVec3i highestGridRes;
		if ( autoFitScale > 0 ) {
			highestCellSize = boundDif.Max() * autoFitScale;
			int s = int(1.0f/autoFitScale) + 2;
			if ( s < 2 ) s = 2;
			highestGridRes.Set(s,s,s);
		} else {
			int highestLevelMult = 1 << (highestLevel-1);
			highestCellSize = _cellSize * highestLevelMult;
			while ( highestLevel>1 && highestCellSize > boundDifMin*2 ) {
				highestLevel--;
				highestLevelMult = 1 << (highestLevel-1);
				highestCellSize = _cellSize * highestLevelMult;
			}
			highestGridRes = IVec3i(boundDif / highestCellSize) + 2;
		}

		auto cellSizeAt = [&]( int level ) {
			return highestCellSize / float( 1 << (highestLevel-level) );
		};
		auto gridResAt = [&]( int level ) {
			int mult = 1 << (highestLevel-level);
			return IVec3i( highestGridRes.x*mult, highestGridRes.y*mult, highestGridRes.z*mult );
		};
		auto cellOf = [&]( const Vec3f &p, float cs, const Vec3f &corner, int cell[3], float interp[3] )
		{
			for ( int d=0; d<3; d++ ) {
				float norm = ( p[d] - corner[d] ) / cs;
				int ix = (int) norm;
				cell[d] = ix;
				interp[d] = norm - (float) ix;
			}
		};

		Vec3f highestGridSize = Vec3f(highestGridRes-1) * highestCellSize;
		Vec3f center = (boundMax + boundMin) / 2;
		Vec3f corner = center - highestGridSize/2;

		// Determine which hierarchy levels carry nodes by tracking occupied grid
		// cells, starting from the coarsest level and refining while the original
		// node-count limit permits. Only positive-intensity lights take part.
		std::vector< std::unordered_set<uint64_t> > occupied(highestLevel+1);
		int activeLights = 0;
		for ( int i=0; i<numLights; i++ ) if ( LightWeight(lightColor[i]) > 0.0f ) activeLights++;
		if ( activeLights == 0 ) {
			// No light contributes to a distribution, but the grid must remain valid:
			// fall back to the brute-force level only.
			numLevels = 1;
			levels = new Level[1];
			std::vector<Vec3f> pos(numLights);
			levels[0].colors = new Color[numLights];
			levels[0].pDev = new Vec3f[numLights];
			levels[0].cov = new Cov3f[numLights];
			levels[0].eigVec = new Vec3f[numLights*3];
			levels[0].eigSigma = new Vec3f[numLights];
			levels[0].nodeId = new uint64_t[numLights];
			levels[0].positions = new Vec3f[numLights];
			for ( int i=0; i<numLights; i++ ) {
				pos[i] = lightPos[i];
				levels[0].positions[i] = lightPos[i];
				levels[0].colors[i] = lightColor[i];
				levels[0].pDev[i].Set(0.0f);
				levels[0].eigVec[i*3+0].Set(1,0,0);
				levels[0].eigVec[i*3+1].Set(0,1,0);
				levels[0].eigVec[i*3+2].Set(0,0,1);
				levels[0].eigSigma[i].Set(0.0f);
				levels[0].nodeId[i] = (1ull<<63) | (uint64_t) i;
			}
			levels[0].pc.Build( numLights, pos.data() );
			levels[0].pointCount = numLights;
			cellSize = highestCellSize;
			gridCorner = corner;
			return true;
		}

		auto insertCells = [&]( int level, std::unordered_set<uint64_t> &setOut )
		{
			float cs = cellSizeAt(level);
			IVec3i res = gridResAt(level);
			for ( int i=0; i<numLights; i++ ) {
				if ( LightWeight(lightColor[i]) <= 0.0f ) continue;
				int cell[3]; float interp[3];
				cellOf( lightPos[i], cs, corner, cell, interp );
				for ( int dz=0; dz<2; dz++ )
					for ( int dy=0; dy<2; dy++ )
						for ( int dx=0; dx<2; dx++ ) {
							float splat = ( dx ? interp[0] : (1-interp[0]) )
							            * ( dy ? interp[1] : (1-interp[1]) )
							            * ( dz ? interp[2] : (1-interp[2]) );
							if ( splat <= 0.0f ) continue;	// zero-weight corners do not create nodes
							int x = cell[0]+dx, y = cell[1]+dy, z = cell[2]+dz;
							assert( x >= 0 && y >= 0 && z >= 0 );
							assert( x < res.x && y < res.y && z < res.z );
							setOut.insert( PackCellKey(x,y,z) );
						}
			}
		};

		insertCells( highestLevel, occupied[highestLevel] );
		int finestLevel = highestLevel;
		for ( int level=highestLevel-1; level>=1; level-- ) {
			size_t nodeCount = occupied[level+1].size() * 8;
			if ( nodeCount > (size_t) numLights/4 ) break;
			insertCells( level, occupied[level] );
			finestLevel = level;
		}

		// tiers[0] is the finest aggregated level, tiers.back() the coarsest.
		std::vector< std::vector<Node> > tiers;

		// Finest aggregated level: splat lights into occupied cells, accumulating
		// weighted mean and full covariance from point observations (zero internal
		// covariance per light).
		{
			float cs = cellSizeAt(finestLevel);
			std::unordered_map<uint64_t,int> nodeIndex;
			std::vector<uint64_t> keys( occupied[finestLevel].begin(), occupied[finestLevel].end() );
			std::sort( keys.begin(), keys.end() );
			std::vector<Node> nodes( keys.size() );
			for ( int k=0; k<(int)keys.size(); k++ ) {
				uint64_t key = keys[k];
				int x = int( key & 0x1FFFFF );
				int y = int( (key >> 21) & 0x1FFFFF );
				int z = int( (key >> 42) & 0x1FFFFF );
				nodes[k].cx = x; nodes[k].cy = y; nodes[k].cz = z;
				nodes[k].key = key;
				nodeIndex[key] = k;
			}
			Cov3f zeroCov(0.0f);
			for ( int i=0; i<numLights; i++ ) {
				float lightW = LightWeight(lightColor[i]);
				if ( lightW <= 0.0f ) continue;
				int cell[3]; float interp[3];
				cellOf( lightPos[i], cs, corner, cell, interp );
				for ( int j=0; j<8; j++ ) {
					int dx = j&1, dy = (j>>1)&1, dz = (j>>2)&1;
					float splat = ( dx ? interp[0] : (1-interp[0]) )
					            * ( dy ? interp[1] : (1-interp[1]) )
					            * ( dz ? interp[2] : (1-interp[2]) );
					if ( splat <= 0.0f ) continue;
					uint64_t key = PackCellKey( cell[0]+dx, cell[1]+dy, cell[2]+dz );
					int nid = nodeIndex[key];
					float w = splat * lightW;
					nodes[nid].Combine( w, lightPos[i], zeroCov );
					nodes[nid].color += lightColor[i] * splat;
				}
			}
			tiers.push_back( std::move(nodes) );
		}

		// Coarsen bottom-up: each parent merges its eight children. The merge adds
		// the child's internal covariance as well as the mean offset term, so the
		// result is the exact weighted mixture covariance.
		for ( int level=finestLevel+1; level<=highestLevel; level++ ) {
			std::unordered_map<uint64_t,int> parentIndex;
			std::vector<uint64_t> parentKeys;
			std::vector<Node> const &children = tiers.back();
			for ( Node const &child : children ) {
				uint64_t key = PackCellKey( child.cx>>1, child.cy>>1, child.cz>>1 );
				if ( parentIndex.find(key) == parentIndex.end() ) {
					parentIndex[key] = -1;	// presence marker; final index is assigned after sorting
					parentKeys.push_back(key);
				}
			}
			std::sort( parentKeys.begin(), parentKeys.end() );
			std::vector<Node> parents( parentKeys.size() );
			for ( int k=0; k<(int)parentKeys.size(); k++ ) {
				uint64_t key = parentKeys[k];
				parentIndex[key] = k;	// indices must follow the sorted node order
				parents[k].cx = int( key & 0x1FFFFF );
				parents[k].cy = int( (key >> 21) & 0x1FFFFF );
				parents[k].cz = int( (key >> 42) & 0x1FFFFF );
				parents[k].key = key;
			}
			for ( Node const &child : children ) {
				uint64_t key = PackCellKey( child.cx>>1, child.cy>>1, child.cz>>1 );
				int pid = parentIndex[key];
				parents[pid].Combine( child.weight, child.mean, child.m2 );
				parents[pid].color += child.color;
			}
			tiers.push_back( std::move(parents) );
		}

		// Skip coarse levels that have too few nodes (based on minLevelLights).
		int keptTiers = (int) tiers.size();
		for ( int t=1; t<keptTiers; t++ ) {
			if ( (int) tiers[t].size() < minLevelLights ) {
				keptTiers = t;
				break;
			}
		}

		numLevels = keptTiers + 1;
		levels = new Level[ numLevels ];

		for ( int t=0; t<keptTiers; t++ ) {
			int level = t + 1;
			std::vector<Node> const &nodes = tiers[t];
			int lightCount = (int) nodes.size();
			Level &thisLevel = levels[level];

			std::vector<Vec3f> pos(lightCount);
			for ( int i=0; i<lightCount; i++ ) pos[i] = nodes[i].mean;
			thisLevel.pc.Build( lightCount, pos.data() );
			thisLevel.pointCount = lightCount;

			thisLevel.colors   = new Color[lightCount];
			thisLevel.pDev     = new Vec3f[lightCount];
			thisLevel.cov      = new Cov3f[lightCount];
			thisLevel.eigVec   = new Vec3f[lightCount*3];
			thisLevel.eigSigma = new Vec3f[lightCount];
			thisLevel.nodeId   = new uint64_t[lightCount];
			thisLevel.positions = new Vec3f[lightCount];

			for ( int i=0; i<lightCount; i++ ) {
				thisLevel.positions[i] = nodes[i].mean;
				thisLevel.colors[i] = nodes[i].color;

				// Normalize the accumulated scatter into the covariance about the mean.
				Cov3f nodeCov;
				float invW = 1.0f / nodes[i].weight;
				for ( int a=0; a<3; a++ )
					for ( int b=0; b<3; b++ ) nodeCov.m[a][b] = nodes[i].m2.m[a][b] * invW;
				thisLevel.cov[i] = nodeCov;
				for ( int d=0; d<3; d++ ) {
					float diag = nodeCov.m[d][d];
					thisLevel.pDev[i][d] = sqrtf( diag > 0.0f ? diag : 0.0f ) * Pi<float>();
				}
				thisLevel.nodeId[i] = nodes[i].key;

				// Precompute the eigen decomposition used by the deterministic sampler.
				Vec3f evec[3];
				Vec3f eval;
				EigenSymmetric3x3( nodeCov, eval, evec );
				for ( int k=0; k<3; k++ ) {
					thisLevel.eigVec[i*3+k] = evec[k];
					thisLevel.eigSigma[i][k] = sqrtf( eval[k] > 0.0f ? eval[k] : 0.0f );
				}
			}
		}

		std::vector<Vec3f> pos( numLights );
		levels[0].colors   = new Color[numLights];
		levels[0].pDev     = new Vec3f[numLights];
		levels[0].cov      = new Cov3f[numLights];
		levels[0].eigVec   = new Vec3f[numLights*3];
		levels[0].eigSigma = new Vec3f[numLights];
		levels[0].nodeId   = new uint64_t[numLights];
		levels[0].positions = new Vec3f[numLights];
		for ( int i=0; i<numLights; i++ ) {
			pos[i] = lightPos[i];
			levels[0].positions[i] = lightPos[i];
			levels[0].colors[i] = lightColor[i];
			levels[0].pDev[i].Set(0.0f);
			levels[0].eigVec[i*3+0].Set(1,0,0);
			levels[0].eigVec[i*3+1].Set(0,1,0);
			levels[0].eigVec[i*3+2].Set(0,0,1);
			levels[0].eigSigma[i].Set(0.0f);
			levels[0].nodeId[i] = (1ull<<63) | (uint64_t) i;
		}
		levels[0].pc.Build( numLights, pos.data() );
		levels[0].pointCount = numLights;
		cellSize = cellSizeAt(finestLevel);
		gridCorner = corner;

		return true;
	}

	// Jacobi eigen decomposition of a symmetric 3x3 matrix.
	// Eigenvalues are returned in descending order with matching eigenvectors.
	static void EigenSymmetric3x3( const Cov3f &cov, Vec3f &eval, Vec3f evec[3] )
	{
		float a[3][3];
		for ( int i=0; i<3; i++ )
			for ( int j=0; j<3; j++ ) a[i][j] = cov.m[i][j];

		evec[0].Set(1,0,0);
		evec[1].Set(0,1,0);
		evec[2].Set(0,0,1);

		const int maxSweeps = 32;
		for ( int sweep=0; sweep<maxSweeps; sweep++ ) {
			for ( int p=0; p<3; p++ ) {
				for ( int q=p+1; q<3; q++ ) {
					float apq = a[p][q];
					if ( fabsf(apq) <= 1e-18f ) continue;
					float tau = ( a[q][q] - a[p][p] ) / ( 2.0f * apq );
					float t;
					if ( tau >= 0.0f ) t =  1.0f / ( tau + sqrtf(1.0f + tau*tau) );
					else               t = -1.0f / ( -tau + sqrtf(1.0f + tau*tau) );
					float c = 1.0f / sqrtf(1.0f + t*t);
					float s = t * c;

					// Explicit 2x2 block update (generic index updates would rotate
					// the block entries twice).
					float app = a[p][p], aqq = a[q][q];
					a[p][p] = c*c*app - 2.0f*s*c*apq + s*s*aqq;
					a[q][q] = s*s*app + 2.0f*s*c*apq + c*c*aqq;
					a[p][q] = 0.0f;
					a[q][p] = 0.0f;
					for ( int k=0; k<3; k++ ) {
						if ( k == p || k == q ) continue;
						float akp = a[k][p], akq = a[k][q];
						a[k][p] = c*akp - s*akq;
						a[p][k] = a[k][p];
						a[k][q] = s*akp + c*akq;
						a[q][k] = a[k][q];
					}
					// A' = R^T A R, so the accumulated eigenvector matrix (rows are
					// eigenvectors) is updated as E' = R^T E by mixing rows p and q.
					Vec3f ep = evec[p], eq = evec[q];
					for ( int k=0; k<3; k++ ) {
						evec[p][k] = c*ep[k] - s*eq[k];
						evec[q][k] = s*ep[k] + c*eq[k];
					}
				}
			}
		}

		eval.Set( a[0][0], a[1][1], a[2][2] );
		// Sort descending.
		for ( int i=0; i<3; i++ ) {
			for ( int j=i+1; j<3; j++ ) {
				if ( eval[j] > eval[i] ) {
					float tmp = eval[i]; eval[i] = eval[j]; eval[j] = tmp;
					Vec3f tmpv = evec[i]; evec[i] = evec[j]; evec[j] = tmpv;
				}
			}
		}
		// Clamp eigenvalues that are numerically zero relative to the principal one,
		// so rank-deficient (e.g. collinear) distributions stay on their line.
		float tol = 1e-6f * ( eval[0] > 0.0f ? eval[0] : 0.0f );
		for ( int k=0; k<3; k++ ) if ( eval[k] < tol ) eval[k] = 0.0f;

		// Exact rank-1 case: Jacobi rotations on a degenerate matrix leave a larger
		// angular error than the data itself. Since C = sigma^2 a a^T, any nonzero
		// column of the original covariance is parallel to the principal axis; take
		// the largest-diagonal one and normalize, so collinear light columns sample
		// exactly on the line.
		if ( eval[0] > 0.0f && eval[1] == 0.0f && eval[2] == 0.0f ) {
			int col = 0;
			if ( cov.m[1][1] > cov.m[col][col] ) col = 1;
			if ( cov.m[2][2] > cov.m[col][col] ) col = 2;
			Vec3f axis( cov.m[0][col], cov.m[1][col], cov.m[2][col] );
			float len = axis.Length();
			if ( len > 0.0f ) {
				axis /= len;
				evec[0] = axis;
				Vec3f perp, perp2;
				axis.GetOrthonormals( perp, perp2 );
				evec[1] = perp;
				evec[2] = perp2;
			}
		}
	}
};

//-------------------------------------------------------------------------------
} // namespace cy
//-------------------------------------------------------------------------------

#endif
