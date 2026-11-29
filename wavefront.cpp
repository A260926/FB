// wavefront.cpp: pausable, node-major batch traversal for float binary BLAS.
//
// The kernel keeps a frontier of node tasks. Every task owns the lanes that
// currently sit on that native node and a cursor per lane, so a budget can cut
// the traversal at any counted operation without restarting a ray. Node
// metadata is copied out of the original tree on first use and reused for the
// whole session, including later Append calls. Triangle hits are evaluated by
// the production adapters BVH::WaveIntersectPrim / BVH::WaveOccludesPrim, so
// the numeric rules (Moeller-Trumbore, indexed vertices, opacity maps) are the
// ones TinyBVH already uses for single rays.
//
// This translation unit deliberately does not define TINYBVH_IMPLEMENTATION:
// the production traversal lives in the TU that includes tiny_bvh.h that way.
// Only the public interface, the public node layout and the inline adapters are
// needed here.

#include "wavefront.h"

#include <cmath>
#include <deque>
#include <limits>
#include <stdexcept>
#include <unordered_map>

namespace tinybvh
{

namespace
{

// Sentinel cursor value for a lane reference that no longer needs work.
constexpr uint32_t REF_DONE = 0xffffffffu;

// Copy of one bvhNode record, taken from the original tree exactly once.
struct NodeRec
{
	bvhvec3 aabbMin;
	bvhvec3 aabbMax;
	uint32_t leftFirst;
	uint32_t triCount;
};

} // namespace

struct WaveBatch::Impl
{
	// ---- immutable session inputs -------------------------------------------------
	const BVH* bvh = nullptr;
	bool emptyTree = false;			// nothing to traverse: all queries resolve as misses

	// ---- one reference to a lane inside a task ------------------------------------
	struct Ref
	{
		uint32_t lane;
		uint32_t cursor;			// interior: next child (0/1); leaf: next primitive slot
	};
	// A native node with the lanes that currently sit on it.
	struct Task
	{
		uint32_t node = 0;
		bool loaded = false;
		bool isLeaf = false;
		uint32_t first = 0;
		uint32_t triCount = 0;
		std::vector<Ref> refs;
		uint32_t active = 0;		// lane references that still need work
	};

	// ---- per-lane state, indexed by session lane id (append order) ----------------
	std::vector<WaveResult> results;	// delivered: Pending lanes keep the exact input ray
	std::vector<Ray> work;				// traversal copy, with the shrinking nearest bound
	std::vector<WaveQuery> query;
	std::vector<uint8_t> hitFound;		// Nearest: an opacity-accepted hit was recorded
	std::vector<std::vector<Task*>> members; // live tasks that still reference the lane
	uint64_t pending = 0;			// lanes not yet settled

	WaveStats stats{};

	// ---- session node cache -------------------------------------------------------
	std::unordered_map<uint32_t, NodeRec> cache;

	// ---- frontier -----------------------------------------------------------------
	// std::deque keeps pointers to elements stable across push_back / pop_front,
	// which the lane membership lists (and the node lookup) rely on.
	std::deque<Task> tasks;
	std::unordered_map<uint32_t, Task*> liveTask; // node -> queued task, for lane merging
	uint64_t nonEmpty = 0;			// tasks with active > 0
	uint64_t peak = 0;

	// ---- helpers ------------------------------------------------------------------
	void BumpPeak() { if (nonEmpty > peak) peak = nonEmpty; }

	// Settlement is O(pending lanes); make it amortized O(1) per lane: the first
	// lane to find the frontier empty walks all lanes once, the others reuse it.
	bool settledWalkDone = false;
	void SettleIfIdle()
	{
		if (nonEmpty != 0 || settledWalkDone) return;
		SettleAll();
		settledWalkDone = true;
	}

	void LoadNode( uint32_t node )
	{
		const BVH::BVHNode& n = bvh->bvhNode[node];
		NodeRec rec;
		rec.aabbMin = n.aabbMin;
		rec.aabbMax = n.aabbMax;
		rec.leftFirst = n.leftFirst;
		rec.triCount = n.triCount;
		cache.emplace( node, rec );
		stats.nodeLoads++;
	}

	void AddLane( uint32_t node, uint32_t lane, uint32_t cursor )
	{
		settledWalkDone = false;
		Task* t = nullptr;
		auto it = liveTask.find( node );
		if (it != liveTask.end()) t = it->second;
		else
		{
			tasks.emplace_back();
			t = &tasks.back();
			t->node = node;
			liveTask[node] = t;
		}
		t->refs.push_back( { lane, cursor } );
		if (results[lane].state == WaveState::Pending)
		{
			if (t->active++ == 0) nonEmpty++, BumpPeak();
			members[lane].push_back( t );
		}
	}

	void PopFront()
	{
		Task& t = tasks.front();
		auto it = liveTask.find( t.node );
		if (it != liveTask.end() && it->second == &t) liveTask.erase( it );
		tasks.pop_front();
	}

	// A lane settled by an any-hit may still be counted in the task whose
	// operation is in flight; StopLane keeps the queued-task bookkeeping exact.
	void StopLane( uint32_t lane )
	{
		results[lane].state = WaveState::Hit;
		results[lane].occluded = true;
		stats.completed++;
		pending--;
		for (Task* t : members[lane])
			if (t->active > 0 && --t->active == 0) nonEmpty--;
		members[lane].clear();
	}

	// This lane reference in this task needs no further work.
	void FinishRef( Task& t, uint32_t lane )
	{
		if (results[lane].state != WaveState::Pending) return; // settled elsewhere; already accounted for
		if (t.active > 0 && --t.active == 0) nonEmpty--;
		auto& v = members[lane];
		for (size_t i = 0; i < v.size(); i++) if (v[i] == &t) { v[i] = v.back(); v.pop_back(); return; }
	}

	void SettleAll()
	{
		for (size_t i = 0; i < results.size(); i++)
		{
			if (results[i].state != WaveState::Pending) continue;
			if (query[i] == WaveQuery::Nearest && hitFound[i])
			{
				results[i].state = WaveState::Hit;
				results[i].ray = work[i]; // production t / u / v / prim
			}
			else results[i].state = WaveState::Miss; // ray: exact input remains
			results[i].occluded = false;
			stats.completed++;
			pending--;
		}
		for (auto& v : members) v.clear();
		tasks.clear();
		liveTask.clear();
		nonEmpty = 0;
	}

	// Called when a walk of the frontier is about to see existing live tasks.
	void TouchFrontier() { settledWalkDone = false; }

	// Production-style slab test; the same bounds and comparisons as the scalar traversal.
	static bool BoxHit( const NodeRec& n, const Ray& ray )
	{
		const float rox = ray.O.x * ray.rD.x, roy = ray.O.y * ray.rD.y, roz = ray.O.z * ray.rD.z;
		const float tx1 = tinybvh_fma( n.aabbMin.x, ray.rD.x, -rox ), tx2 = tinybvh_fma( n.aabbMax.x, ray.rD.x, -rox );
		const float ty1 = tinybvh_fma( n.aabbMin.y, ray.rD.y, -roy ), ty2 = tinybvh_fma( n.aabbMax.y, ray.rD.y, -roy );
		const float tz1 = tinybvh_fma( n.aabbMin.z, ray.rD.z, -roz ), tz2 = tinybvh_fma( n.aabbMax.z, ray.rD.z, -roz );
		const float tmin = tinybvh_max( tinybvh_max( tinybvh_min( tx1, tx2 ), tinybvh_min( ty1, ty2 ) ),
			tinybvh_max( tinybvh_min( tz1, tz2 ), 0.0f ) );
		const float tmax = tinybvh_min( tinybvh_min( tinybvh_max( tx1, tx2 ), tinybvh_max( ty1, ty2 ) ),
			tinybvh_min( tinybvh_max( tz1, tz2 ), ray.hit.t ) );
		return tmax >= tmin;
	}

	// ---- one counted operation ----------------------------------------------------
	// Returns 1 when a node load, a box test or a triangle test was executed.
	size_t ProcessOneOp()
	{
		Task& t = tasks.front();
		if (t.active == 0) return 0;

		if (!t.loaded)
		{
			auto it = cache.find( t.node );
			if (it == cache.end()) { LoadNode( t.node ); return 1; } // node load: a pause point
			t.loaded = true;
			t.isLeaf = it->second.triCount > 0;
			t.first = it->second.leftFirst;
			t.triCount = it->second.triCount;
		}

		if (t.isLeaf)
		{
			size_t idx = 0;
			for (; idx < t.refs.size(); idx++)
			{
				const Ref& r = t.refs[idx];
				if (r.cursor == REF_DONE) continue;
				if (results[r.lane].state != WaveState::Pending) continue;
				if (r.cursor >= t.triCount) continue;
				break;
			}
			if (idx == t.refs.size()) return 0;
			Ref& r = t.refs[idx];
			const uint32_t lane = r.lane;
			Ray& ray = work[lane];
			const uint32_t prim = bvh->primIdx[t.first + r.cursor];
			stats.triangleTests++;
			if (query[lane] == WaveQuery::Any)
			{
				if (bvh->WaveOccludesPrim( ray, prim ))
				{
					StopLane( lane ); // this lane stops everywhere, including here
					return 1;
				}
			}
			else if (bvh->WaveIntersectPrim( ray, prim )) hitFound[lane] = 1;
			if (++r.cursor >= t.triCount) r.cursor = REF_DONE, FinishRef( t, lane );
			return 1;
		}

		// Interior node: test the next untested child for one lane.
		size_t idx = 0;
		for (; idx < t.refs.size(); idx++)
		{
			const Ref& r = t.refs[idx];
			if (r.cursor == REF_DONE) continue;
			if (results[r.lane].state != WaveState::Pending) continue;
			if (r.cursor >= 2) continue;
			break;
		}
		if (idx == t.refs.size()) return 0;
		Ref& r = t.refs[idx];
		const uint32_t lane = r.lane;
		const uint32_t child = t.first + r.cursor;
		// Child bounds are node metadata: read them from the original tree at most once.
		auto it = cache.find( child );
		if (it == cache.end()) { LoadNode( child ); return 1; } // node load: a pause point
		const NodeRec rec = it->second; // copy: adding the child task may rehash the cache
		Ray& ray = work[lane];
		const uint32_t next = r.cursor + 1;
		r.cursor = next;
		stats.boxTests++;
		if (BoxHit( rec, ray )) AddLane( child, lane, 0 );
		if (next >= 2) r.cursor = REF_DONE, FinishRef( t, lane );
		return 1;
	}

	// ---- input handling -----------------------------------------------------------
	static void Validate( const BVH& tree, const std::vector<Ray>& rays, const std::vector<WaveQuery>& queries )
	{
		if (rays.size() != queries.size())
			throw std::invalid_argument( "WaveBatch: rays and queries differ in length" );
		for (WaveQuery q : queries)
			if (q != WaveQuery::Nearest && q != WaveQuery::Any)
				throw std::invalid_argument( "WaveBatch: unknown WaveQuery value" );
		for (const Ray& r : rays)
		{
			if (!std::isfinite( r.O.x ) || !std::isfinite( r.O.y ) || !std::isfinite( r.O.z ) ||
				!std::isfinite( r.D.x ) || !std::isfinite( r.D.y ) || !std::isfinite( r.D.z ))
				throw std::invalid_argument( "WaveBatch: non-finite ray origin or direction" );
			if (r.D.x == 0 && r.D.y == 0 && r.D.z == 0)
				throw std::invalid_argument( "WaveBatch: zero ray direction" );
			if (!std::isfinite( r.hit.t ) || !(r.hit.t > 0))
				throw std::invalid_argument( "WaveBatch: hit.t must be positive and finite" );
		}
		// The BVH is only read, but a failed construction must not throw past an
		// unusable tree; the layout and geometry checks live in Supported().
		(void)tree;
	}

	static bool Supported( const BVH& tree )
	{
		if (tree.layout != LAYOUT_BVH) return false;			// wide / GPU / verbose layouts
		if (tree.isTLAS()) return false;						// instance hierarchy
		if (tree.hasCustomGeom() || tree.customIsOccluded) return false;
		if (tree.isSpatiallySplit()) return false;				// BuildHQ: split primitives
		if (tree.bvhNode && tree.triCount > 0 && !tree.verts) return false; // AABB / custom input
		return true;
	}

	// Validate, then append the rays to the session. Does not load nodes.
	void AppendValidated( const std::vector<Ray>& rays, const std::vector<WaveQuery>& queries )
	{
		const size_t base = results.size();
		const size_t n = rays.size();
		results.reserve( base + n );
		work.reserve( base + n );
		query.reserve( base + n );
		hitFound.reserve( base + n );
		members.reserve( base + n );
		for (size_t i = 0; i < n; i++)
		{
			WaveResult r;
			r.state = WaveState::Pending;
			r.ray = rays[i];
			r.occluded = false;
			results.push_back( r );
			work.push_back( rays[i] );
			query.push_back( queries[i] );
			hitFound.push_back( 0 );
			members.emplace_back();
		}
		pending += n;
		if (n == 0) return;
		if (emptyTree)
		{
			// Nothing to traverse: resolve the new lanes as misses without any operation.
			for (size_t i = base; i < results.size(); i++)
			{
				results[i].state = WaveState::Miss;
				results[i].occluded = false;
				stats.completed++;
				pending--;
			}
			return;
		}
		for (size_t i = 0; i < n; i++) AddLane( 0, (uint32_t)(base + i), 0 );
	}
};

WaveBatch::WaveBatch( const BVH& bvh, const std::vector<Ray>& rays, const std::vector<WaveQuery>& queries )
	: impl( new Impl() )
{
	// Validate everything before any state is created.
	Impl::Validate( bvh, rays, queries );
	if (!Impl::Supported( bvh ))
		throw std::invalid_argument( "WaveBatch: unsupported BVH layout or geometry" );
	if (!bvh.bvhNode && bvh.triCount > 0)
		throw std::invalid_argument( "WaveBatch: BVH node data is not available" );
	impl->bvh = &bvh;
	impl->emptyTree = (bvh.bvhNode == nullptr) || bvh.usedNodes == 0 || bvh.triCount == 0;
	impl->AppendValidated( rays, queries );
}

WaveBatch::~WaveBatch() = default;

size_t WaveBatch::Append( const std::vector<Ray>& rays, const std::vector<WaveQuery>& queries )
{
	Impl::Validate( *impl->bvh, rays, queries );
	const size_t first = impl->results.size();
	impl->AppendValidated( rays, queries );
	return first;
}

size_t WaveBatch::Step( size_t budget )
{
	if (budget == 0) return 0; // no state change at all
	size_t ops = 0;
	while (ops < budget)
	{
		if (impl->nonEmpty == 0) break;
		while (!impl->tasks.empty() && impl->tasks.front().active == 0) impl->PopFront();
		if (impl->tasks.empty()) break;
		impl->TouchFrontier();
		const size_t got = impl->ProcessOneOp();
		if (got == 0)
		{
			// An emptied front task is not an operation.
			impl->PopFront();
			continue;
		}
		ops += got;
	}
	impl->SettleIfIdle();
	return ops;
}

bool WaveBatch::Done() const { return impl->pending == 0; }

const std::vector<WaveResult>& WaveBatch::Results() const { return impl->results; }

WaveStats WaveBatch::Stats() const
{
	WaveStats s = impl->stats;
	s.peakTasks = impl->peak;
	return s;
}

// ----------------------------------------------------------------------------
// Production bundle entry point.
//
// BVH::IntersectBundle / IsOccludedBundle (binary float BLAS) and the scalar
// fallback of BVH4_CPU route here when ENABLE_WAVEFRONT_BUNDLES_FLOAT is set,
// i.e. when the build force-includes wavefront.h. TINYBVH_BUNDLE_RAYS rays are
// traced by one WaveBatch instance with a single large budget; the returned
// cost is the counted work, matching the bundle API's cost convention.
// ----------------------------------------------------------------------------
namespace impl
{
int32_t tinybvh_wave_bundle( const BVHBase<float, uint32_t>* base, Ray<float, uint32_t>* rays, bool* occluded )
{
	const BVH<float, uint32_t>* bvh = static_cast<const BVH<float, uint32_t>*>( base );
	std::vector<Ray<float, uint32_t>> rayCopy( rays, rays + TINYBVH_BUNDLE_RAYS );
	const std::vector<WaveQuery> queries( TINYBVH_BUNDLE_RAYS, occluded ? WaveQuery::Any : WaveQuery::Nearest );
	try
	{
		WaveBatch batch( *bvh, rayCopy, queries );
		batch.Step( std::numeric_limits<size_t>::max() );
		const std::vector<WaveResult>& results = batch.Results();
		if (occluded) for (uint32_t i = 0; i < TINYBVH_BUNDLE_RAYS; i++) occluded[i] = results[i].occluded;
		else for (uint32_t i = 0; i < TINYBVH_BUNDLE_RAYS; i++) rays[i] = results[i].ray;
		const WaveStats s = batch.Stats();
		return (int32_t)( s.nodeLoads + s.boxTests + s.triangleTests );
	}
	catch (const std::invalid_argument&)
	{
		// Degenerate rays that the batch interface rejects: keep the legacy per-ray result.
		int32_t cost = 0;
		if (occluded) for (uint32_t i = 0; i < TINYBVH_BUNDLE_RAYS; i++) occluded[i] = bvh->IsOccluded( rays[i] ), cost++;
		else for (uint32_t i = 0; i < TINYBVH_BUNDLE_RAYS; i++) cost += bvh->Intersect( rays[i] );
		return cost;
	}
}
} // namespace impl

} // namespace tinybvh
