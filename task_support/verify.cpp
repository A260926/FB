// CPU-only verification for the reproducible covariance-based Lighting Grid Hierarchy sampling.
// Build/run: see run_verify.sh (no window or shader required).
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <vector>
#include <map>
#include <algorithm>
#include "cyLightingGrid.h"

using namespace cy;

static uint32_t Bits( float f ) { uint32_t u; std::memcpy(&u,&f,4); return u; }
static bool SameFloat( float a, float b ) { return Bits(a) == Bits(b); }

static float LightWeight( const Color &c )
{
	return ( c.r > 0 ? c.r : 0 ) + ( c.g > 0 ? c.g : 0 ) + ( c.b > 0 ? c.b : 0 );
}

// Jacobi eigen decomposition of a symmetric 3x3 matrix; eigenvalues sorted descending.
static void Eigen3( const Cov3f &cov, Vec3f &eval, Vec3f evec[3] )
{
	double a[3][3];
	for ( int i=0; i<3; i++ ) for ( int j=0; j<3; j++ ) a[i][j] = cov.m[i][j];
	evec[0].Set(1,0,0); evec[1].Set(0,1,0); evec[2].Set(0,0,1);
	for ( int sweep=0; sweep<16; sweep++ ) {
		for ( int p=0; p<3; p++ ) for ( int q=p+1; q<3; q++ ) {
			if ( std::fabs(a[p][q]) <= 1e-18 ) continue;
			double tau = ( a[q][q] - a[p][p] ) / ( 2 * a[p][q] );
			double t = tau >= 0 ? 1/(tau+std::sqrt(1+tau*tau)) : -1/(-tau+std::sqrt(1+tau*tau));
			double c = 1/std::sqrt(1+t*t), s = t*c;
			double app = a[p][p], aqq = a[q][q], apq = a[p][q];
			a[p][p] = c*c*app - 2*s*c*apq + s*s*aqq;
			a[q][q] = s*s*app + 2*s*c*apq + c*c*aqq;
			a[p][q] = a[q][p] = 0;
			for ( int k=0; k<3; k++ ) {
				if ( k == p || k == q ) continue;
				double akp = a[k][p], akq = a[k][q];
				a[k][p] = a[p][k] = c*akp - s*akq;
				a[k][q] = a[q][k] = s*akp + c*akq;
			}
			// E' = R^T E: mix eigenvector rows p and q.
			Vec3f ep = evec[p], eq = evec[q];
			for ( int k=0; k<3; k++ ) {
				evec[p][k]=(float)(c*ep[k]-s*eq[k]);
				evec[q][k]=(float)(s*ep[k]+c*eq[k]);
			}
		}
	}
	eval.Set( (float)a[0][0], (float)a[1][1], (float)a[2][2] );
	for ( int i=0; i<3; i++ ) for ( int j=i+1; j<3; j++ )
		if ( eval[j] > eval[i] ) { std::swap(eval[i],eval[j]); std::swap(evec[i],evec[j]); }
	// Mirror the library's rank-deficient handling for the measurement axis.
	float tol = 1e-6f * ( eval[0] > 0 ? eval[0] : 0 );
	for ( int k=0; k<3; k++ ) if ( eval[k] < tol ) eval[k] = 0;
	if ( eval[0] > 0 && eval[1] == 0 && eval[2] == 0 ) {
		int col = 0;
		if ( cov.m[1][1] > cov.m[col][col] ) col = 1;
		if ( cov.m[2][2] > cov.m[col][col] ) col = 2;
		Vec3f axis( cov.m[0][col], cov.m[1][col], cov.m[2][col] );
		axis.Normalize();
		Vec3f p0, p1; axis.GetOrthonormals(p0,p1);
		evec[0]=axis; evec[1]=p0; evec[2]=p1;
	}
}

struct RefStats {
	double W = 0;
	Vec3f mean = Vec3f(0,0,0);
	Color color = Color(0,0,0);
	Cov3f cov;
};

// Independently recomputes a node's weighted mean/covariance/color directly from
// the raw lights. Hierarchy nodes are unions of finest-level cells (coarse nodes
// are produced by merging, not by re-splatting), so every light is splatted at the
// finest cell size and each splat corner is mapped to the queried node by the
// stable grid-coordinate prefix. Uses only public node ids, the grid corner, and
// the finest cell size.
static RefStats RecomputeNode( int level, uint64_t key, const std::vector<Vec3f> &lights,
                               const std::vector<Color> &colors, const Vec3f &corner, float finestCS )
{
	int tx = int( key & 0x1FFFFF );
	int ty = int( (key >> 21) & 0x1FFFFF );
	int tz = int( (key >> 42) & 0x1FFFFF );
	int shift = level - 1;	// level 1 is the finest aggregated level
	RefStats r;
	double m2[3][3] = {};
	double sx=0, sy=0, sz=0;
	for ( size_t li=0; li<lights.size(); li++ ) {
		float w = LightWeight(colors[li]);
		if ( w <= 0 ) continue;
		const Vec3f &p = lights[li];
		float norm[3], interp[3]; int cell[3];
		for ( int d=0; d<3; d++ ) {
			norm[d] = ( p[d] - corner[d] ) / finestCS;
			cell[d] = (int) norm[d];
			interp[d] = norm[d] - (float) cell[d];
		}
		for ( int j=0; j<8; j++ ) {
			int fx = cell[0] + (j&1);
			int fy = cell[1] + ((j>>1)&1);
			int fz = cell[2] + ((j>>2)&1);
			if ( (fx >> shift) != tx || (fy >> shift) != ty || (fz >> shift) != tz ) continue;
			float splat = ( (j&1) ? interp[0] : (1-interp[0]) )
			            * ( ((j>>1)&1) ? interp[1] : (1-interp[1]) )
			            * ( ((j>>2)&1) ? interp[2] : (1-interp[2]) );
			if ( splat <= 0 ) continue;
			double sw = splat * w;
			r.W += sw;
			sx += sw*p.x; sy += sw*p.y; sz += sw*p.z;
			for ( int i=0; i<3; i++ ) for ( int jj=0; jj<3; jj++ ) m2[i][jj] += sw*p[i]*p[jj];
			r.color += colors[li] * splat;
		}
	}
	assert( r.W > 0 );
	r.mean.Set( (float)(sx/r.W), (float)(sy/r.W), (float)(sz/r.W) );
	for ( int i=0; i<3; i++ ) for ( int j=0; j<3; j++ )
		r.cov.m[i][j] = (float)( m2[i][j]/r.W - (double)r.mean[i]*(double)r.mean[j] );
	return r;
}

struct LevelReport {
	int nodes = 0;
	float maxMeanErr = 0;          // stored mean vs sample mean
	float maxCovRelSampled = 0;    // stored cov vs sample cov
	float maxCovRelRecomputed = 0; // stored cov vs direct raw-light recomputation
	float maxColorRel = 0;
	float maxLineDeviation = 0;    // rank-1 scenes: distance of samples to the principal line
	float minEigenvalue = 1e30f;
	int fullRankNodes = 0;
};

struct Scene {
	const char *name;
	std::vector<Vec3f> pos;
	std::vector<Color> col;
	bool rankOne;
};

static Scene MakeLineScene()
{
	Scene s; s.name = "same-color diagonal light strip (rank 1)"; s.rankOne = true;
	const int N = 2048;
	for ( int i=0; i<N; i++ ) {
		float t = i * 0.004f;
		s.pos.push_back( Vec3f(t, t, t) );
		s.col.push_back( Color(0.8f, 0.8f, 0.8f) );
	}
	// Zero-intensity lights, placed inside the scene bounds but off the line:
	// they must not alter any distribution or break the grid.
	for ( int i=0; i<4; i++ ) {
		s.pos.push_back( Vec3f(1.0f + i*0.5f, 2.0f, 3.0f) );
		s.col.push_back( Color(0,0,0) );
	}
	return s;
}

static Scene MakeTwoAxisScene()
{
	Scene s; s.name = "two non-coaxial light strips (full rank after merging)"; s.rankOne = false;
	const int N = 1024;
	for ( int i=0; i<N; i++ ) {
		float t = i * 0.008f;
		s.pos.push_back( Vec3f(t, 0.0f, 0.0f) );
		s.col.push_back( Color(1.0f, 0.25f, 0.1f) );
	}
	Vec3f dir( 0.0f, 1.0f, 2.0f );
	dir = dir.GetNormalized();
	Vec3f start( 1.0f, 1.0f, 1.0f );
	for ( int i=0; i<N; i++ ) {
		Vec3f p = start + dir * ( i * 0.008f );
		s.pos.push_back( p );
		s.col.push_back( Color(0.1f, 0.4f, 1.0f) );
	}
	return s;
}

struct Rec { int level; int id; Vec3f p; Color c; };

int main()
{
	const int M = 2048;                 // samples per node for the statistics comparison
	const uint64_t SEED = 0xC0FFEE123ull;
	const float CELL = 0.125f;
	const int HIGHEST = 6;

	std::cout << std::setprecision(5);
	int failures = 0;

	auto runScene = [&]( Scene &scene ) {
		std::cout << "\n=== " << scene.name << " ===\n";
		LightingGridHierarchy grid;
		bool ok = grid.Build( scene.pos.data(), scene.col.data(), (int)scene.pos.size(), 1, CELL, HIGHEST );
		assert( ok );
		std::cout << "levels=" << grid.GetNumLevels() << " finest cell size=" << grid.GetCellSize() << "\n";
		assert( grid.GetNumLevels() >= 3 );
		int sceneFullRankNodes = 0;

		// Level 0 is the fine layer of exact lights: check its invariants directly.
		{
			int n0 = grid.GetLightCount(0);
			assert( n0 == (int) scene.pos.size() );
			for ( int i=0; i<n0; i++ ) {
				Vec3f sp[2]; Color sc[2];
				grid.GetLightSamples( 0, i, 2, SEED, sp, sc );
				assert( (sp[0]-grid.GetLightPos(0,i)).LengthSquared() == 0.0f );
				assert( (sp[1]-grid.GetLightPos(0,i)).LengthSquared() == 0.0f );
				Color c0 = grid.GetLightIntens(0,i);
				assert( SameFloat(sc[0].r, c0.r*0.5f) && SameFloat(sc[1].r, c0.r - sc[0].r) );
				Cov3f z = grid.GetLightCovariance(0,i);
				for ( int a=0; a<3; a++ ) for ( int b=0; b<3; b++ ) assert( z.m[a][b] == 0.0f );
			}
			std::cout << "level 0 nodes=" << n0 << " (exact lights: zero covariance, samples lock to the light position)\n";
		}

		for ( int level=1; level<grid.GetNumLevels(); level++ ) {
			LevelReport rep;
			float finestCS = grid.GetCellSize();
			const Vec3f &corner = grid.GetGridCorner();

			int nodeCount = grid.GetLightCount(level);
			rep.nodes = nodeCount;
			assert( rep.nodes > 0 );

			for ( int i=0; i<nodeCount; i++ ) {
				Vec3f mean = grid.GetLightPos(level, i);
				Cov3f cov = grid.GetLightCovariance(level, i);
				uint64_t key = grid.GetLightNodeId(level, i);

				Vec3f eval;
				Vec3f evec[3];
				Eigen3( cov, eval, evec );
				rep.minEigenvalue = std::min( rep.minEigenvalue, eval[2] );
				if ( eval[2] > 1e-6f * eval[0] ) rep.fullRankNodes++;

				// Deterministic samples.
				std::vector<Vec3f> sp(M);
				std::vector<Color> sc(M);
				grid.GetLightSamples( level, i, M, SEED, sp.data(), sc.data() );

				// Sample mean / covariance. Errors use an absolute position scale,
				// since rank-deficient nodes have near-zero standard deviation.
				Vec3f sm(0,0,0);
				for ( int k=0; k<M; k++ ) sm += sp[k] * (1.0f/M);
				Cov3f scov;
				for ( int k=0; k<M; k++ ) scov.AddOuter( sp[k]-sm, 1.0f/M );
				float meanErr = (sm-mean).Length();
				rep.maxMeanErr = std::max( rep.maxMeanErr, meanErr );
				float fro=0, diff=0;
				for ( int a=0; a<3; a++ ) for ( int b=0; b<3; b++ ) {
					fro += cov.m[a][b]*cov.m[a][b];
					float d = scov.m[a][b]-cov.m[a][b];
					diff += d*d;
				}
				rep.maxCovRelSampled = std::max( rep.maxCovRelSampled,
				                                  std::sqrt(diff) / ( std::sqrt(fro) + 1e-12f ) );

				// Exact RGB conservation of the node sample split.
				// Structural bit-exact guarantee: n-1 equal steps plus one remainder.
				Color stored = grid.GetLightIntens(level, i);
				Color step = stored / (float) M;
				for ( int k=0; k<M-1; k++ )
					for ( int ch=0; ch<3; ch++ ) {
						if ( !SameFloat(sc[k][ch], step[ch]) ) {
							std::cout << "  FAIL step construction L" << level << " node " << i << "\n";
							failures++;
						}
					}
				Color rem = stored - step*(float)(M-1);
				for ( int ch=0; ch<3; ch++ )
					if ( !SameFloat(sc[M-1][ch], rem[ch]) ) {
						std::cout << "  FAIL remainder construction L" << level << " node " << i << "\n";
						failures++;
					}
				// Accumulated in double: the constructed pieces must reconstruct the stored value.
				double dsum[3] = {};
				for ( int k=0; k<M; k++ ) for ( int ch=0; ch<3; ch++ ) dsum[ch] += sc[k][ch];
				for ( int ch=0; ch<3; ch++ ) {
					float tol = 1e-6f * std::max(1.0f, std::fabs(stored[ch]));
					rep.maxColorRel = std::max( rep.maxColorRel,
					                            std::fabs((float)dsum[ch]-stored[ch]) / std::max(1.0f, std::fabs(stored[ch])) );
					if ( std::fabs((float)dsum[ch]-stored[ch]) > tol ) {
						std::cout << "  FAIL rgb conservation L" << level << " node " << i << " ch " << ch
						          << " sum=" << dsum[ch] << " stored=" << stored[ch] << "\n";
						failures++;
					}
				}

				// Independent recomputation from the raw lights (finest-resolution splat
				// merged by node prefix).
				RefStats ref = RecomputeNode( level, key, scene.pos, scene.col, corner, finestCS );
				float refDiff=0, refFro=0;
				for ( int a=0; a<3; a++ ) for ( int b=0; b<3; b++ ) {
					refFro += ref.cov.m[a][b]*ref.cov.m[a][b];
					float d = ref.cov.m[a][b]-cov.m[a][b];
					refDiff += d*d;
				}
				rep.maxCovRelRecomputed = std::max( rep.maxCovRelRecomputed,
				                                    std::sqrt(refDiff) / ( std::sqrt(refFro) + 1e-12f ) );
				float meanRefErr = (ref.mean-mean).Length();
				rep.maxMeanErr = std::max( rep.maxMeanErr, meanRefErr );
				for ( int ch=0; ch<3; ch++ ) {
					float den = std::fabs(ref.color[ch]) > 1e-9f ? std::fabs(ref.color[ch]) : 1e-9f;
					rep.maxColorRel = std::max( rep.maxColorRel, std::fabs(ref.color[ch]-stored[ch]) / den );
				}

				// Rank-1: every sample must stay on the principal line (absolute deviation).
				if ( scene.rankOne ) {
					assert( eval[1] <= 1e-6f*eval[0] && eval[2] <= 1e-6f*eval[0] );
					Vec3f d = evec[0];
					for ( int k=0; k<M; k++ ) {
						Vec3f o = sp[k] - mean;
						Vec3f perp = o - d * o.Dot(d);
						rep.maxLineDeviation = std::max( rep.maxLineDeviation, perp.Length() );
					}
				}
			}

			std::cout << "level " << level << " nodes=" << rep.nodes
			          << " | maxMeanErr(abs)=" << rep.maxMeanErr
			          << " | covRel vs samples=" << rep.maxCovRelSampled
			          << " | covRel vs raw recompute=" << rep.maxCovRelRecomputed
			          << " | colorRel=" << rep.maxColorRel
			          << " | fullRankNodes=" << rep.fullRankNodes;
			if ( scene.rankOne ) std::cout << " | maxLineDev(abs)=" << rep.maxLineDeviation
			                               << " minEig=" << rep.minEigenvalue;
			std::cout << "\n";

			// Statistical tolerances for 2048 low-discrepancy Gaussian samples.
			// The recomputed-covariance allowance covers single-precision build versus
			// double-precision reference accumulation on the smallest-weight nodes.
			if ( !( rep.maxMeanErr < 0.05f ) ) { std::cout << "  FAIL mean tolerance\n"; failures++; }
			if ( !( rep.maxCovRelSampled < 0.10f ) ) { std::cout << "  FAIL sampled covariance tolerance\n"; failures++; }
			if ( !( rep.maxCovRelRecomputed < 0.05f ) ) { std::cout << "  FAIL recomputed covariance tolerance\n"; failures++; }
			if ( !( rep.maxColorRel < 1e-4f ) ) { std::cout << "  FAIL color tolerance\n"; failures++; }
			if ( scene.rankOne && !( rep.maxLineDeviation < 1e-5f ) ) { std::cout << "  FAIL rank-1 line constraint\n"; failures++; }
			sceneFullRankNodes += rep.fullRankNodes;
		}
		if ( !scene.rankOne && sceneFullRankNodes == 0 ) {
			std::cout << "  FAIL expected full-rank nodes on the merged coarse levels\n";
			failures++;
		}
	};

	Scene line = MakeLineScene();
	Scene twoAxis = MakeTwoAxisScene();
	runScene( line );
	runScene( twoAxis );

	// --- Order/history independence and exact per-sample reproducibility -------
	std::cout << "\n=== reproducibility and call-order independence ===\n";
	{
		LightingGridHierarchy g1, g2;
		g1.Build( twoAxis.pos.data(), twoAxis.col.data(), (int)twoAxis.pos.size(), 1, CELL, HIGHEST );
		g2.Build( twoAxis.pos.data(), twoAxis.col.data(), (int)twoAxis.pos.size(), 1, CELL, HIGHEST );
		Vec3f P( 5.0f, 5.0f, 40.0f ), P2( -30.0f, 12.0f, 7.0f );

		auto collect = [&]( LightingGridHierarchy &g, const Vec3f &pos, int samples, uint64_t seed ) {
			std::vector<Rec> recs;
			g.Light( pos, 1.0f, samples, seed, [&]( int lv, int id, const Vec3f &p, const Color &c ){
				recs.push_back( {lv,id,p,c} );
			} );
			return recs;
		};

		std::vector<Rec> A = collect( g1, P, 8, SEED );

		// Different evaluations with different seeds/sample counts happen first.
		std::vector<Rec> noise = collect( g2, P2, 3, 999 );
		(void) noise;
		int someLevel = 1;
		Vec3f tmpP[5]; Color tmpC[5];
		for ( int i=0; i<5; i++ ) g2.GetLightSamples( someLevel, i % 2, 5, 777, tmpP, tmpC );
		std::vector<Rec> B = collect( g2, P, 8, SEED );

		if ( A.size() != B.size() ) { std::cout << "FAIL callback count differs: " << A.size() << " vs " << B.size() << "\n"; failures++; }
		int mismatches = 0;
		for ( size_t k=0; k<std::min(A.size(),B.size()); k++ ) {
			if ( A[k].level != B[k].level || A[k].id != B[k].id ) { mismatches++; continue; }
			for ( int d=0; d<3; d++ ) if ( !SameFloat(A[k].p[d],B[k].p[d]) ) mismatches++;
			for ( int d=0; d<3; d++ ) if ( !SameFloat(A[k].c[d],B[k].c[d]) ) mismatches++;
		}
		std::cout << "callbacks=" << A.size() << " bit-exact mismatches after interleaved calls=" << mismatches << "\n";
		if ( mismatches != 0 ) failures++;

		// Reversed enumeration via GetLightSamples must give identical per-node arrays.
		std::map<int, std::pair<std::vector<Vec3f>,std::vector<Color>>> fwd, rev;
		int nodeCount = g1.GetLightCount(1);
		for ( int i=0; i<nodeCount; i++ ) {
			fwd[i].first.resize(M); fwd[i].second.resize(M);
			g1.GetLightSamples( 1, i, M, SEED, fwd[i].first.data(), fwd[i].second.data() );
		}
		for ( int i=nodeCount-1; i>=0; i-- ) {
			rev[i].first.resize(M); rev[i].second.resize(M);
			g1.GetLightSamples( 1, i, M, SEED, rev[i].first.data(), rev[i].second.data() );
		}
		int revMismatch = 0;
		for ( int i=0; i<nodeCount; i++ )
			for ( int k=0; k<M; k++ )
				for ( int d=0; d<3; d++ ) {
					if ( !SameFloat(fwd[i].first[k][d], rev[i].first[k][d]) ) revMismatch++;
					if ( !SameFloat(fwd[i].second[k][d], rev[i].second[k][d]) ) revMismatch++;
				}
		std::cout << "reversed GetLightSamples bit-exact mismatches=" << revMismatch << "\n";
		if ( revMismatch != 0 ) failures++;

		// Different seed must change the sequence; same node id + seed must not.
		Vec3f pa[16], pb[16]; Color ca[16], cb[16];
		g1.GetLightSamples( 2, 0, 16, 111, pa, ca );
		g1.GetLightSamples( 2, 0, 16, 222, pb, cb );
		bool seedChanges = false;
		for ( int k=0; k<16; k++ ) for ( int d=0; d<3; d++ ) if ( !SameFloat(pa[k][d],pb[k][d]) ) seedChanges = true;
		std::cout << "different seed produces different positions: " << ( seedChanges ? "yes" : "NO" ) << "\n";
		if ( !seedChanges ) failures++;

		// Distance transition contribution is conserved exactly by the sample split.
		const int NSPLIT = 7;
		std::map<int,Color> single;
		g1.Light( P, 1.0f, [&]( int lv, int id, const Vec3f&, const Color &c ){
			if ( lv > 0 ) single[ lv*1000000 + id ] = c;
		} );
		std::map<int, std::vector<Color>> split;
		g1.Light( P, 1.0f, NSPLIT, SEED, [&]( int lv, int id, const Vec3f&, const Color &c ){
			if ( lv > 0 ) split[ lv*1000000 + id ].push_back(c);
		} );
		int conserveFail = 0;
		for ( auto &kv : single ) {
			auto it = split.find(kv.first);
			if ( it == split.end() || (int) it->second.size() != NSPLIT ) { conserveFail++; continue; }
			Color expectStep = kv.second / (float) NSPLIT;
			Color expectRem  = kv.second - expectStep*(float)(NSPLIT-1);
			for ( int k=0; k<NSPLIT-1; k++ )
				for ( int d=0; d<3; d++ )
					if ( !SameFloat(it->second[k][d], expectStep[d]) ) conserveFail++;
			for ( int d=0; d<3; d++ )
				if ( !SameFloat(it->second[NSPLIT-1][d], expectRem[d]) ) conserveFail++;
			// And the pieces must reconstruct the distance-weighted node contribution.
			double dsum[3] = {};
			for ( auto &cc : it->second ) for ( int d=0; d<3; d++ ) dsum[d] += cc[d];
			for ( int d=0; d<3; d++ )
				if ( std::fabs((float)dsum[d]-kv.second[d]) > 1e-6f*std::max(1.0f,std::fabs(kv.second[d])) ) conserveFail++;
		}
		std::cout << "node RGB total equals distance-weighted contribution, structural failures=" << conserveFail << "\n";
		if ( conserveFail != 0 ) failures++;

		// Legacy stochastic API still works and stays finite.
		int legacyCalls = 0;
		g1.Light( P, 1.0f, 4, [&]( int, int, const Vec3f &p, const Color &c ){
			legacyCalls++;
			assert( p.IsFinite() && c.IsFinite() );
		} );
		std::cout << "legacy stochastic overload callbacks=" << legacyCalls << " (all finite)\n";
		if ( legacyCalls == 0 ) failures++;
	}

	// --- Zero-intensity-only grid must not break anything ----------------------
	std::cout << "\n=== zero / negative intensity edge cases ===\n";
	{
		Vec3f bp[4] = { Vec3f(0,0,0), Vec3f(1,0,0), Vec3f(0,1,0), Vec3f(0,0,1) };
		Color bc[4] = { Color(0,0,0), Color(0,0,0), Color(0,0,0), Color(0,0,0) };
		LightingGridHierarchy g;
		bool ok = g.Build( bp, bc, 4, 1, 1.0f, 3 );
		assert( ok );
		int calls = 0;
		g.Light( Vec3f(2,2,2), 1.0f, 4, SEED, [&]( int, int, const Vec3f &p, const Color &c ){
			calls++;
			assert( p.IsFinite() && c.IsFinite() && c.IsBlack() );
		} );
		std::cout << "all-zero grid: levels=" << g.GetNumLevels() << " callbacks=" << calls << "\n";
		if ( calls != 4 ) failures++;

		Vec3f np[3] = { Vec3f(0,0,0), Vec3f(1,1,1), Vec3f(2,2,2) };
		Color nc[3] = { Color(-1.0f, 2.0f, 0.0f), Color(0.5f, 0.5f, 0.5f), Color(0,0,0) };
		LightingGridHierarchy g2;
		assert( g2.Build( np, nc, 3, 1, 1.0f, 2 ) );
		g2.Light( Vec3f(3,3,3), 1.0f, 4, SEED, [&]( int, int, const Vec3f &p, const Color &c ){
			assert( p.IsFinite() && c.IsFinite() );
		} );
		std::cout << "negative-channel grid builds and samples remain finite\n";
	}

	std::cout << "\n" << ( failures == 0 ? "ALL CHECKS PASSED" : "CHECKS FAILED" ) << " (" << failures << " failures)\n";
	return failures == 0 ? 0 : 1;
}
