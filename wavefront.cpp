/*
WaveBatch implementation: node-major, cooperatively scheduled, budgeted
wavefront traversal over TinyBVH's float binary triangle BLAS.

Design summary
--------------
* Every submitted ray owns a private working Ray copy and a global session
  slot id (= its index in WaveBatch::Results, stable across Appends).
* The queue holds one WaveTask per native BVH node that currently has active
  work.  A task owns a list of progress cohorts: lanes that share the same
  cursor position inside that node.  Lanes submitted later at a node join as a
  fresh cohort at cursor zero, so a late lane re-tests the leaf's earlier
  primitives while an older cohort keeps its cursor and never repeats tests.
* The session node cache loads each native node metadata from the original
  bvhNode pool at most once; nodeLoads counts those real loads only.
* The atomic counted operations are exactly: one node load, one
  (lane, child) slab test, one (lane, primitive) triangle test.  Pausing
  between any two of them is what Step(budget) does.  The operation stream is
  deterministic; budget chunking only changes where a Step stops.
* Triangle/opacity evaluation is the production BVHBase code reached through
  the narrow WaveIntersectTriangle / WaveTriangleOccludes adapters.  Box tests
  reproduce the production SLAB_TEST_TWO_NODES arithmetic for one child.
*/

#include "wavefront.h"

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <deque>
#include <unordered_map>
#include <vector>

namespace tinybvh {

namespace {

// One lane's mutable traversal state.  Results[] stays pristine until the
// lane settles; the working ray is what the kernel tightens.
struct WaveLane
{
	Ray work;
	WaveQuery query = WaveQuery::Nearest;
	WaveState state = WaveState::Pending;
	bool found = false;		// Nearest: an opaque candidate tightened hit.t
	int refs = 0;			// number of queued cohort memberships still open
};

// A group of lanes at the same progress position within one node task.
struct WaveCohort
{
	std::vector<uint32_t> lanes;
	size_t cursor = 0;				// flat op cursor (see leaf/interior encoding)
	bool done = false;
	// Interior-node scratch: first child slab result per lane position.
	std::vector<float> firstDist;
	std::vector<unsigned char> firstHit;
	// Interior routing accumulated while the cohort's lanes finish their
	// second child test; flushed as grouped child cohorts at cohort end.
	std::vector<uint32_t> routeChildA;
	std::vector<uint32_t> routeChildB;
};

// One queue entry per native node.  WaveTask objects live in a std::deque so
// pointers held by the node->task map stay stable across push/pop at ends.
struct WaveTask
{
	uint32_t node = 0;
	std::vector<WaveCohort> cohorts;
};

// Exact one-child slab test, mirroring SLAB_TEST_TWO_NODES in tiny_bvh_base.h
// (same sign selection on rD, same fma/order, same sentinel predicates).
inline bool WaveChildBox( const Ray& ray, const BVH::BVHNode& child, float& distOut )
{
	const float rox = ray.O.x * ray.rD.x;
	const float roy = ray.O.y * ray.rD.y;
	const float roz = ray.O.z * ray.rD.z;
	const bool posX = ray.rD.x >= 0.0f;
	const bool posY = ray.rD.y >= 0.0f;
	const bool posZ = ray.rD.z >= 0.0f;
	const float tx1 = tinybvh_fma( posX ? child.aabbMin.x : child.aabbMax.x, ray.rD.x, -rox );
	const float ty1 = tinybvh_fma( posY ? child.aabbMin.y : child.aabbMax.y, ray.rD.y, -roy );
	const float tz1 = tinybvh_fma( posZ ? child.aabbMin.z : child.aabbMax.z, ray.rD.z, -roz );
	const float tx2 = tinybvh_fma( posX ? child.aabbMax.x : child.aabbMin.x, ray.rD.x, -rox );
	const float ty2 = tinybvh_fma( posY ? child.aabbMax.y : child.aabbMin.y, ray.rD.y, -roy );
	const float tz2 = tinybvh_fma( posZ ? child.aabbMax.z : child.aabbMin.z, ray.rD.z, -roz );
	const float tmin = tinybvh_max( tinybvh_max( tx1, ty1 ), tinybvh_max( tz1, 0.0f ) );
	const float tmax = tinybvh_min( tinybvh_min( tx2, ty2 ), tinybvh_min( tz2, ray.hit.t ) );
	if ( tmax >= tmin ) { distOut = tmin; return true; }
	return false;
}

void ValidateWaveInputs( const BVH& bvh, const std::vector<Ray>& rays,
						const std::vector<WaveQuery>& queries )
{
	if ( rays.size() != queries.size() )
		throw std::invalid_argument( "WaveBatch: ray and query arrays must have the same length" );
	// Recognizable unsupported layouts are rejected up front; no tree scan.
	if ( bvh.isTLAS() || bvh.hasCustomGeom() || bvh.isOverAABBs() )
		throw std::invalid_argument( "WaveBatch: only the float binary triangle BLAS (tinybvh::BVH) is supported" );
	for ( size_t i = 0; i < rays.size(); ++i )
	{
		const Ray& r = rays[i];
		if ( !tinybvh_isfinite( r.O.x ) || !tinybvh_isfinite( r.O.y ) || !tinybvh_isfinite( r.O.z ) ||
			 !tinybvh_isfinite( r.D.x ) || !tinybvh_isfinite( r.D.y ) || !tinybvh_isfinite( r.D.z ) )
			throw std::invalid_argument( "WaveBatch: ray origin and direction must be finite" );
		if ( r.D.x == 0.0f && r.D.y == 0.0f && r.D.z == 0.0f )
			throw std::invalid_argument( "WaveBatch: ray direction must not be all zero" );
		if ( !tinybvh_isfinite( r.hit.t ) || !( r.hit.t > 0.0f ) )
			throw std::invalid_argument( "WaveBatch: ray.hit.t must be finite and positive" );
		if ( queries[i] != WaveQuery::Nearest && queries[i] != WaveQuery::Any )
			throw std::invalid_argument( "WaveBatch: unknown WaveQuery value" );
	}
}

} // anonymous namespace

// The whole scheduling kernel.  WaveBatch is a thin pimpl wrapper around this.
class WaveCore
{
public:
	WaveCore( const BVH& bvh, const std::vector<Ray>& rays, const std::vector<WaveQuery>& queries,
			  const uint32_t* opmapOverride, uint32_t opmapOverrideN )
		: m_bvh( bvh ),
		  m_opmap( opmapOverride ? opmapOverride : bvh.opmap ),
		  m_opmapN( opmapOverride ? opmapOverrideN : bvh.opmapN )
	{
		ValidateWaveInputs( m_bvh, rays, queries );
		const size_t n = rays.size();
		m_results.reserve( n );
		m_lanes.reserve( n );
		for ( size_t i = 0; i < n; ++i ) AddSlot( rays[i], queries[i] );
		if ( TreeEmpty() )
		{
			// No native root node: every ray misses immediately.
			for ( uint32_t id = 0; id < (uint32_t)n; ++id ) SettleMiss( id );
			return;
		}
		std::vector<uint32_t> rootIds;
		rootIds.reserve( n );
		for ( uint32_t i = 0; i < (uint32_t)n; ++i ) rootIds.push_back( i );
		EnqueueCohort( 0, std::move( rootIds ) );
	}

	size_t Append( const std::vector<Ray>& rays, const std::vector<WaveQuery>& queries )
	{
		// Full pre-check first: a throw leaves session, results and stats untouched.
		ValidateWaveInputs( m_bvh, rays, queries );
		const size_t first = m_results.size();
		const uint32_t base = (uint32_t)m_lanes.size();
		for ( size_t i = 0; i < rays.size(); ++i ) AddSlot( rays[i], queries[i] );
		if ( TreeEmpty() )
		{
			for ( size_t i = 0; i < rays.size(); ++i ) SettleMiss( base + (uint32_t)i );
			return first;
		}
		std::vector<uint32_t> ids;
		ids.reserve( rays.size() );
		for ( size_t i = 0; i < rays.size(); ++i ) ids.push_back( base + (uint32_t)i );
		// Registers root work only: no node load and no intersection here.
		EnqueueCohort( 0, std::move( ids ) );
		return first;
	}

	size_t Step( size_t budget )
	{
		if ( budget == 0 ) return 0;
		const uint64_t before = TotalOps();
		size_t used = 0;
		while ( used < budget )
		{
			if ( !PumpCountedOp() ) break;	// queue drained
			++used;
		}
		ReapFinishedFront();
		const uint64_t after = TotalOps();
		return (size_t)( after - before );
	}

	bool Done() const { return m_queue.empty(); }

	const std::vector<WaveResult>& Results() const { return m_results; }

	WaveStats Stats() const
	{
		WaveStats s;
		s.nodeLoads = m_stats.nodeLoads;
		s.boxTests = m_stats.boxTests;
		s.triangleTests = m_stats.triangleTests;
		s.completed = m_stats.completed;
		s.peakTasks = m_stats.peakTasks;
		return s;
	}

private:
	bool TreeEmpty() const { return m_bvh.bvhNode == nullptr; }
	uint64_t TotalOps() const { return m_stats.nodeLoads + m_stats.boxTests + m_stats.triangleTests; }

	void AddSlot( const Ray& r, WaveQuery q )
	{
		WaveResult result;
		result.state = WaveState::Pending;
		result.occluded = false;
		result.ray = r;		// pristine input copy, kept until settlement
		m_results.push_back( std::move( result ) );
		WaveLane lane;
		lane.work = r;
		lane.query = q;
		m_lanes.push_back( std::move( lane ) );
	}

	void SettleNearest( uint32_t id )
	{
		WaveLane& lane = m_lanes[id];
		if ( lane.state != WaveState::Pending ) return;
		lane.state = lane.found ? WaveState::Hit : WaveState::Miss;
		WaveResult& out = m_results[id];
		out.state = lane.state;
		out.occluded = false;
		out.ray = lane.work;	// carries production hit t/u/v/prim or untouched input
		++m_stats.completed;
	}

	void SettleAnyHit( uint32_t id )
	{
		WaveLane& lane = m_lanes[id];
		if ( lane.state != WaveState::Pending ) return;
		lane.state = WaveState::Hit;
		lane.refs = 0;			// all remaining memberships are skipped without tests
		WaveResult& out = m_results[id];
		out.state = WaveState::Hit;
		out.occluded = true;
		// out.ray keeps the caller's ray field-for-field.
		++m_stats.completed;
	}

	void SettleAnyMiss( uint32_t id )
	{
		WaveLane& lane = m_lanes[id];
		if ( lane.state != WaveState::Pending ) return;
		lane.state = WaveState::Miss;
		WaveResult& out = m_results[id];
		out.state = WaveState::Miss;
		out.occluded = false;
		// out.ray keeps the caller's ray (the working copy was never mutated).
		++m_stats.completed;
	}

	// Empty-tree settlement: no node or primitive exists, so every query misses
	// and the input ray is preserved field-for-field.
	void SettleMiss( uint32_t id )
	{
		WaveLane& lane = m_lanes[id];
		if ( lane.state != WaveState::Pending ) return;
		lane.state = WaveState::Miss;
		WaveResult& out = m_results[id];
		out.state = WaveState::Miss;
		out.occluded = false;
		out.ray = lane.work;
		++m_stats.completed;
	}

	// Attach a lane group as a fresh cohort of the task for nodeIdx, creating
	// the task (and queue entry) if no active task for that node exists.
	void EnqueueCohort( uint32_t nodeIdx, std::vector<uint32_t> ids )
	{
		if ( ids.empty() ) return;
		auto it = m_taskMap.find( nodeIdx );
		if ( it != m_taskMap.end() )
		{
			AddCohort( *it->second, std::move( ids ) );
			return;
		}
		WaveTask task;
		task.node = nodeIdx;
		AddCohort( task, std::move( ids ) );
		m_queue.push_back( std::move( task ) );
		m_taskMap.emplace( nodeIdx, &m_queue.back() );
		m_stats.peakTasks = std::max<uint64_t>( m_stats.peakTasks, (uint64_t)m_queue.size() );
	}

	void AddCohort( WaveTask& task, std::vector<uint32_t> ids )
	{
		for ( uint32_t id : ids ) ++m_lanes[id].refs;
		task.cohorts.emplace_back();
		task.cohorts.back().lanes = std::move( ids );
	}

	// Session node metadata cache: first access is a real counted load.
	bool LoadNode( uint32_t nodeIdx )
	{
		if ( nodeIdx < m_nodeCache.size() && m_nodeCache[nodeIdx] != nullptr ) return false;
		if ( nodeIdx >= m_nodeCache.size() ) m_nodeCache.resize( (size_t)nodeIdx + 1, nullptr );
		m_nodeCache[nodeIdx] = &m_bvh.bvhNode[nodeIdx];
		++m_stats.nodeLoads;
		return true;
	}

	void FinishCohort( WaveCohort& cohort )
	{
		cohort.done = true;
		for ( uint32_t id : cohort.lanes )
		{
			WaveLane& lane = m_lanes[id];
			if ( lane.state != WaveState::Pending ) continue;	// Any early hit already settled
			if ( --lane.refs <= 0 )
			{
				if ( lane.query == WaveQuery::Nearest ) SettleNearest( id );
				else SettleAnyMiss( id );
			}
		}
	}

	// Drop front tasks whose cohorts all finished.  Called after each Step so
	// Done() reflects the queue and budget exhaustion leaves no shell behind.
	void ReapFinishedFront()
	{
		while ( !m_queue.empty() )
		{
			WaveTask& task = m_queue.front();
			bool active = false;
			for ( const WaveCohort& c : task.cohorts )
				if ( !c.done ) { active = true; break; }
			if ( active ) break;
			m_taskMap.erase( task.node );
			m_queue.pop_front();
		}
	}

	// Advance the deterministic operation stream until exactly one counted
	// operation has been performed (node load / box test / triangle test) or
	// the queue is drained.  Zero-cost transitions (skipping settled lanes,
	// finishing cohorts, reaping shells, spawning child cohorts) are folded
	// into this call and never consume budget.
	bool PumpCountedOp()
	{
		for ( ;; )
		{
			if ( m_queue.empty() ) return false;
			WaveTask& task = m_queue.front();
			if ( LoadNode( task.node ) ) return true;	// counted node load

			WaveCohort* cohort = nullptr;
			for ( WaveCohort& c : task.cohorts )
				if ( !c.done ) { cohort = &c; break; }
			if ( cohort == nullptr )
			{
				m_taskMap.erase( task.node );
				m_queue.pop_front();
				continue;
			}

			const BVH::BVHNode& node = *m_nodeCache[task.node];
			if ( node.triCount > 0 )
			{
				if ( LeafStep( task, *cohort, node ) ) return true;	// one triangle test
			}
			else
			{
				if ( InteriorStep( task, *cohort, node ) ) return true;	// one box test
			}
		}
	}

	// Leaf cursor encoding: flat op over T primitives x L lanes, prim-major
	// then lane: op = primPos * L + lanePos.  Returns true when one triangle
	// test was actually performed (counted).
	bool LeafStep( WaveTask& /*task*/, WaveCohort& cohort, const BVH::BVHNode& node )
	{
		const size_t L = cohort.lanes.size();
		const uint32_t T = node.triCount;
		const size_t total = (size_t)T * L;
		if ( cohort.cursor >= total )
		{
			FinishCohort( cohort );
			return false;
		}
		const size_t op = cohort.cursor++;
		const uint32_t primPos = (uint32_t)( op / L );
		const uint32_t lanePos = (uint32_t)( op % L );
		const uint32_t id = cohort.lanes[lanePos];
		WaveLane& lane = m_lanes[id];
		if ( lane.state != WaveState::Pending ) return false;	// stopped Any lane

		const uint32_t slot = node.leftFirst + primPos;
		const uint32_t pi = m_bvh.primIdx[slot];
		uint32_t i0, i1, i2;
		if ( m_bvh.vertIdx != nullptr )
		{
			i0 = m_bvh.vertIdx[pi * 3];
			i1 = m_bvh.vertIdx[pi * 3 + 1];
			i2 = m_bvh.vertIdx[pi * 3 + 2];
		}
		else
		{
			i0 = pi * 3;
			i1 = pi * 3 + 1;
			i2 = pi * 3 + 2;
		}

		++m_stats.triangleTests;
		if ( lane.query == WaveQuery::Nearest )
		{
			// Production TriHit + opacity rule, tightening lane.work.
			if ( m_bvh.WaveIntersectTriangle( lane.work, pi, i0, i1, i2, m_opmap, m_opmapN ) )
				lane.found = true;
		}
		else
		{
			// Production occlusion + opacity rule; first opaque hit stops lane.
			if ( m_bvh.WaveTriangleOccludes( lane.work, pi, i0, i1, i2, m_opmap, m_opmapN ) )
				SettleAnyHit( id );
		}

		if ( cohort.cursor >= total ) FinishCohort( cohort );
		return true;
	}

	// Interior cursor encoding: each lane has two child box ops, child A
	// (bvhNode[leftFirst]) then child B (bvhNode[leftFirst+1]):
	// op = lanePos * 2 + childStep.  Returns true when one box test counted.
	bool InteriorStep( WaveTask& task, WaveCohort& cohort, const BVH::BVHNode& node )
	{
		const size_t L = cohort.lanes.size();
		const size_t total = L * 2;
		if ( cohort.cursor >= total )
		{
			FlushInteriorRoutes( node, cohort );
			FinishCohort( cohort );
			return false;
		}
		if ( cohort.firstDist.size() != L )
		{
			cohort.firstDist.assign( L, 0.0f );
			cohort.firstHit.assign( L, 0 );
			cohort.routeChildA.clear();
			cohort.routeChildB.clear();
			cohort.routeChildA.reserve( L );
			cohort.routeChildB.reserve( L );
		}
		const size_t op = cohort.cursor++;
		const uint32_t lanePos = (uint32_t)( op / 2 );
		const uint32_t childStep = (uint32_t)( op % 2 );
		const uint32_t id = cohort.lanes[lanePos];
		WaveLane& lane = m_lanes[id];
		if ( lane.state != WaveState::Pending ) return false;	// stopped Any lane

		const uint32_t childANode = node.leftFirst;
		const uint32_t childBNode = node.leftFirst + 1;
		// Child AABBs are the operands of the box tests; read them from the
		// original tree.  The child node's own task load (nodeLoads) happens
		// later if the lane is routed into that child.
		const BVH::BVHNode& childA = m_bvh.bvhNode[childANode];
		const BVH::BVHNode& childB = m_bvh.bvhNode[childBNode];

		++m_stats.boxTests;
		if ( childStep == 0 )
		{
			float dist = 0.0f;
			const bool hit = WaveChildBox( lane.work, childA, dist );
			cohort.firstHit[lanePos] = hit ? 1u : 0u;
			cohort.firstDist[lanePos] = dist;
			return true;
		}

		// Second child test for this lane; combine both results and route the
		// lane into every hit child as part of this cohort's grouped lists.
		float distB = 0.0f;
		const bool hitB = WaveChildBox( lane.work, childB, distB );
		const bool hitA = cohort.firstHit[lanePos] != 0;
		const float distA = cohort.firstDist[lanePos];
		if ( hitA ) cohort.routeChildA.push_back( id );
		if ( hitB ) cohort.routeChildB.push_back( id );
		(void)distA; (void)distB;
		if ( cohort.cursor >= total )
		{
			FlushInteriorRoutes( node, cohort );
			FinishCohort( cohort );
		}
		return true;
	}

	void FlushInteriorRoutes( const BVH::BVHNode& node, WaveCohort& cohort )
	{
		// Child node indices are the pair stored in the interior node.
		if ( !cohort.routeChildA.empty() )
			EnqueueCohort( node.leftFirst, std::move( cohort.routeChildA ) );
		if ( !cohort.routeChildB.empty() )
			EnqueueCohort( node.leftFirst + 1, std::move( cohort.routeChildB ) );
	}

	const BVH& m_bvh;
	const uint32_t* m_opmap;
	uint32_t m_opmapN;
	std::vector<WaveResult> m_results;
	std::vector<WaveLane> m_lanes;
	std::deque<WaveTask> m_queue;
	std::unordered_map<uint32_t, WaveTask*> m_taskMap;
	std::vector<const BVH::BVHNode*> m_nodeCache;
	WaveStats m_stats;
};

// ---------------------------------------------------------------------------
// WaveBatch public API (pimpl)
// ---------------------------------------------------------------------------

struct WaveBatch::Impl
{
	WaveCore core;
	Impl( const BVH& bvh, const std::vector<Ray>& rays, const std::vector<WaveQuery>& queries,
		  const uint32_t* opmapOverride, uint32_t opmapOverrideN )
		: core( bvh, rays, queries, opmapOverride, opmapOverrideN ) {}
};

WaveBatch::WaveBatch( const BVH& bvh, const std::vector<Ray>& rays, const std::vector<WaveQuery>& queries )
	: m_impl( new Impl( bvh, rays, queries, nullptr, 0 ) )
{
}

WaveBatch::~WaveBatch() { delete m_impl; }

size_t WaveBatch::Append( const std::vector<Ray>& rays, const std::vector<WaveQuery>& queries )
{
	return m_impl->core.Append( rays, queries );
}

size_t WaveBatch::Step( size_t budget ) { return m_impl->core.Step( budget ); }

bool WaveBatch::Done() const { return m_impl->core.Done(); }

const std::vector<WaveResult>& WaveBatch::Results() const { return m_impl->core.Results(); }

WaveStats WaveBatch::Stats() const { return m_impl->core.Stats(); }

// ---------------------------------------------------------------------------
// Production bundle bridge runners and registrar
// ---------------------------------------------------------------------------

int32_t WaveBundleRunNearest( const BVH& tree, Ray* rays, uint32_t count,
							  const uint32_t* opmapOverride, uint32_t opmapNOverride )
{
	std::vector<Ray> input;
	input.reserve( count );
	for ( uint32_t i = 0; i < count; ++i ) input.push_back( rays[i] );
	std::vector<WaveQuery> queries( count, WaveQuery::Nearest );
	WaveCore core( tree, input, queries, opmapOverride, opmapNOverride );
	while ( !core.Done() ) core.Step( static_cast<size_t>( -1 ) );
	const std::vector<WaveResult>& results = core.Results();
	for ( uint32_t i = 0; i < count; ++i ) rays[i] = results[i].ray;
	const WaveStats s = core.Stats();
	return static_cast<int32_t>( s.nodeLoads + s.boxTests + s.triangleTests );
}

int32_t WaveBundleRunOccluded( const BVH& tree, const Ray* rays, bool* occluded, uint32_t count,
							   const uint32_t* opmapOverride, uint32_t opmapNOverride )
{
	std::vector<Ray> input;
	input.reserve( count );
	for ( uint32_t i = 0; i < count; ++i ) input.push_back( rays[i] );
	std::vector<WaveQuery> queries( count, WaveQuery::Any );
	WaveCore core( tree, input, queries, opmapOverride, opmapNOverride );
	while ( !core.Done() ) core.Step( static_cast<size_t>( -1 ) );
	const std::vector<WaveResult>& results = core.Results();
	for ( uint32_t i = 0; i < count; ++i ) occluded[i] = results[i].occluded;
	const WaveStats s = core.Stats();
	return static_cast<int32_t>( s.nodeLoads + s.boxTests + s.triangleTests );
}

namespace {

// Installs the wave kernel into the production bundle bridge at process start.
struct WaveBridgeRegistrar
{
	WaveBridgeRegistrar()
	{
		wave_bridge::bundleNearestFloat = &WaveBundleRunNearest;
		wave_bridge::bundleOccludedFloat = &WaveBundleRunOccluded;
	}
} g_waveBridgeRegistrar;

} // anonymous namespace

} // namespace tinybvh
