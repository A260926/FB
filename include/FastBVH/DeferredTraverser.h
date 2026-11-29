#pragma once

#include <FastBVH/BVH.h>
#include <FastBVH/Intersection.h>
#include <FastBVH/Ray.h>
#include <FastBVH/TraversalCore.h>
#include <FastBVH/Vector3.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <new>
#include <utility>
#include <vector>

namespace FastBVH {

//! \brief The verdict a material filter returns for a candidate hit.
//! A filter either accepts the candidate, rejects it outright, or defers
//! the decision to the caller (for example, while a texture is loading).
enum class FilterDecision {
  //! The candidate is opaque and may become the closest visible hit.
  Accept,
  //! The candidate is transparent; traversal must keep looking.
  Reject,
  //! The caller will decide later through @ref DeferredTraverser::resolve.
  Defer,
};

//! \brief A candidate whose material verdict is still outstanding.
template <typename Float, typename Primitive>
struct PendingHit final {
  //! A non-zero handle used to resolve the candidate later.
  uint64_t ticket = 0;
  //! The candidate exactly as the intersector reported it.
  Intersection<Float, Primitive> intersection;
};

//! \brief The observable state of a deferred query.
enum class DeferredStatus {
  //! Geometry work remains and can still change the result.
  Running,
  //! No geometry work remains, but pending candidates could still change it.
  Waiting,
  //! A visible hit was accepted and every closer candidate was ruled out.
  Hit,
  //! No visible hit exists for the closed distance window.
  Miss,
};

//! \brief Work counters for a deferred query.  Filter invocations are
//! counted separately from the geometric work.
struct DeferredStats final {
  //! Node AABB checks performed.
  uint64_t node_tests = 0;
  //! Intersector invocations performed.
  uint64_t primitive_tests = 0;
  //! Material filter invocations performed.
  uint64_t filter_calls = 0;
};

//! \brief An incremental, resumable ray query whose material verdicts can
//! be supplied asynchronously.
//!
//! Geometry (node boxes and primitive intersections) is advanced by
//! @ref advance; material filtering is kept strictly separate.  A candidate
//! reported with @ref FilterDecision::Defer is stored as a pending record
//! and is *not* treated as an occluder: traversal keeps searching past it
//! until the caller resolves it.
//!
//! Only accepted candidates tighten the closest-hit bound, and only an
//! accepted candidate is ever returned by @ref result.  Pending candidates
//! that can no longer beat the accepted result are cancelled: their ticket
//! is dropped and later resolution attempts return false.
//!
//! Queries are move-only.  Moving transfers every pending ticket to the
//! destination query; the source query is left terminated and empty.
//! Tickets are invalid once their owning query is destroyed or the
//! candidate is settled.
//!
//! \tparam Float The floating point type, @c float or @c double.
//! \tparam Primitive The primitive type stored by the BVH.
//! \tparam Intersector The type of the primitive intersector.
//! \tparam Filter The material filter type.  It is invoked exactly once per
//! finite, in-window candidate as @c Filter(const Intersection<Float,
//! Primitive>&) and returns a @ref FilterDecision.
template <typename Float, typename Primitive, typename Intersector, typename Filter>
class DeferredTraverser final {
  using Engine = TraversalCore::Engine<Float, Primitive, Intersector>;

  //! A candidate whose verdict is outstanding.  The flattened leaf-slot
  //! index (the primitive's position in the built primitive array) is kept
  //! for the deterministic equal-distance tie-break.
  struct Pending final {
    //! The public, non-zero handle.
    uint64_t ticket;
    //! The candidate intersection.
    Intersection<Float, Primitive> intersection;
    //! The primitive's slot index in the flattened, built primitive array.
    uint32_t slot;
  };

  //! Adapter that lets the shared engine deliver candidates to this query.
  class Visitor final {
    DeferredTraverser& query_;

   public:
    explicit Visitor(DeferredTraverser& query) noexcept : query_(query) {}

    bool should_stop() const noexcept { return false; }

    Float upper_bound() const noexcept { return query_.best_.t; }

    void on_hit(const Intersection<Float, Primitive>& candidate, uint32_t slot) { query_.offer(candidate, slot); }
  };

  //! The BVH being queried.
  const BVH<Float, Primitive>* bvh_;
  //! The ray/primitive intersector.
  Intersector intersector_;
  //! The material filter.
  Filter filter_;
  //! The ray, stored by value.
  Ray<Float> ray_;
  //! The closed distance window.
  Float window_min_;
  Float window_max_;

  //! The visibility state.
  DeferredStatus status_ = DeferredStatus::Running;

  //! The accepted, visible closest hit.
  Intersection<Float, Primitive> best_;
  //! The flattened leaf-slot index of the accepted hit, for the tie-break.
  uint32_t best_slot_ = 0;

  //! Outstanding candidates.
  std::vector<Pending> pending_;
  //! Public view of @ref pending_, rebuilt whenever it changes.
  std::vector<PendingHit<Float, Primitive>> pending_view_;

  //! True once no geometry remains that could change the result.
  bool finished_ = false;
  //! True when the BVH has no primitives at all.
  bool empty_tree_ = false;

  //! The engine is constructed lazily, so the constructor performs no work.
  typename std::aligned_storage<sizeof(Engine), alignof(Engine)>::type engine_storage_;
  bool engine_ready_ = false;

  //! Counters.
  uint64_t node_tests_ = 0;
  uint64_t primitive_tests_ = 0;
  uint64_t filter_calls_ = 0;
  //! Work units performed by the most recent @ref advance call.
  std::size_t last_work_ = 0;

  Engine& engine() noexcept { return *reinterpret_cast<Engine*>(&engine_storage_); }

  void ensureEngine() {
    if (!engine_ready_) {
      new (&engine_storage_) Engine(*bvh_, intersector_, ray_, window_min_, window_max_);
      engine_ready_ = true;
    }
  }

  void destroyEngine() {
    if (engine_ready_) {
      engine().~Engine();
      engine_ready_ = false;
    }
  }

  //! True when @p a strictly beats @p b.  Equal distances are broken in
  //! favour of the smaller flattened leaf-slot index.
  static bool strictlyCloser(const Intersection<Float, Primitive>& a, uint32_t a_slot,
                             const Intersection<Float, Primitive>& b, uint32_t b_slot) noexcept {
    if (a.t < b.t) {
      return true;
    }
    if (a.t > b.t) {
      return false;
    }
    return a_slot < b_slot;
  }

  //! Rebuilds the public pending view from the internal records.  The
  //! ticket-stable order of @ref pending_ is preserved.
  void syncPendingView() {
    pending_view_.clear();
    pending_view_.reserve(pending_.size());
    for (std::size_t i = 0; i < pending_.size(); ++i) {
      pending_view_.push_back(PendingHit<Float, Primitive>{pending_[i].ticket, pending_[i].intersection});
    }
  }

  //! Drops pending records that cannot strictly beat the accepted hit.
  void cancelLosers() {
    std::size_t kept = 0;
    for (std::size_t i = 0; i < pending_.size(); ++i) {
      const Pending& record = pending_[i];
      const bool still_relevant =
          !best_ || strictlyCloser(record.intersection, record.slot, best_, best_slot_);
      if (still_relevant) {
        pending_[kept++] = record;
      }
    }
    pending_.resize(kept);
    syncPendingView();
  }

  //! Commits a visible candidate, then cancels candidates that cannot win.
  void acceptCandidate(const Intersection<Float, Primitive>& candidate, uint32_t slot) {
    if (!best_ || strictlyCloser(candidate, slot, best_, best_slot_)) {
      best_ = candidate;
      best_slot_ = slot;
    }
    cancelLosers();
  }

  //! Updates @ref finished_ and recomputes @ref status_.
  //!
  //! Only a fully settled query (no remaining geometry and no outstanding
  //! candidate) may report Hit or Miss.  Waiting means geometry can make no
  //! further progress while at least one pending candidate can still change
  //! the outcome.
  void refresh() {
    if (!finished_) {
      if (empty_tree_) {
        finished_ = true;
      } else if (engine_ready_ && !engine().hasWork(best_.t)) {
        finished_ = true;
      }
    }

    if (!finished_) {
      status_ = DeferredStatus::Running;
      return;
    }

    if (!pending_.empty()) {
      status_ = DeferredStatus::Waiting;
    } else {
      status_ = best_ ? DeferredStatus::Hit : DeferredStatus::Miss;
    }
  }

  //! Offers a fresh candidate to the material filter.
  void offer(const Intersection<Float, Primitive>& candidate, uint32_t slot) {
    ++filter_calls_;
    const FilterDecision decision = filter_(candidate);

    if (decision == FilterDecision::Accept) {
      acceptCandidate(candidate, slot);
    } else if (decision == FilterDecision::Defer) {
      // A deferred candidate that can no longer beat the accepted result is
      // cancelled on arrival: it never receives a ticket.
      if (best_ && !strictlyCloser(candidate, slot, best_, best_slot_)) {
        return;
      }
      Pending record;
      record.ticket = TraversalCore::allocateTicket();
      record.intersection = candidate;
      record.slot = slot;
      pending_.push_back(record);
      syncPendingView();
    }
    // Reject: the candidate is transparent, so nothing is stored.
  }

 public:
  //! Constructs a deferred query.  No intersection work is performed here.
  //! \param bvh The BVH to traverse; it must outlive the query.
  //! \param intersector The ray/primitive intersector.
  //! \param filter The material filter.
  //! \param ray The ray to trace.  Its direction must be finite and non-zero,
  //! but it need not be normalized.
  //! \param tmin The smallest accepted scale, with 0 <= tmin <= tmax.
  //! \param tmax The largest accepted scale; both bounds are inclusive.
  DeferredTraverser(const BVH<Float, Primitive>& bvh, Intersector intersector, Filter filter, const Ray<Float>& ray,
                    Float tmin, Float tmax)
      : bvh_(&bvh),
        intersector_(std::move(intersector)),
        filter_(std::move(filter)),
        ray_(ray),
        window_min_(tmin),
        window_max_(tmax) {
    empty_tree_ = bvh_->getNodes().size() == 0 || bvh_->getPrimitives().size() == 0;
    if (empty_tree_) {
      finished_ = true;
      status_ = DeferredStatus::Miss;
    }
  }

  DeferredTraverser(const DeferredTraverser&) = delete;
  DeferredTraverser& operator=(const DeferredTraverser&) = delete;

  DeferredTraverser(DeferredTraverser&& other) noexcept
      : bvh_(other.bvh_),
        intersector_(std::move(other.intersector_)),
        filter_(std::move(other.filter_)),
        ray_(other.ray_),
        window_min_(other.window_min_),
        window_max_(other.window_max_),
        status_(other.status_),
        best_(other.best_),
        best_slot_(other.best_slot_),
        pending_(std::move(other.pending_)),
        pending_view_(std::move(other.pending_view_)),
        finished_(other.finished_),
        empty_tree_(other.empty_tree_),
        node_tests_(other.node_tests_),
        primitive_tests_(other.primitive_tests_),
        filter_calls_(other.filter_calls_),
        last_work_(other.last_work_) {
    if (other.engine_ready_) {
      new (&engine_storage_) Engine(std::move(other.engine()));
      engine_ready_ = true;
      other.engine().~Engine();
      other.engine_ready_ = false;
    }
    // The moved-from query owns no tickets and cannot make progress.
    other.pending_.clear();
    other.pending_view_.clear();
    other.best_ = Intersection<Float, Primitive>();
    other.status_ = DeferredStatus::Miss;
    other.finished_ = true;
    other.last_work_ = 0;
  }

  DeferredTraverser& operator=(DeferredTraverser&& other) noexcept {
    if (this != &other) {
      destroyEngine();
      bvh_ = other.bvh_;
      intersector_ = std::move(other.intersector_);
      filter_ = std::move(other.filter_);
      ray_ = other.ray_;
      window_min_ = other.window_min_;
      window_max_ = other.window_max_;
      status_ = other.status_;
      best_ = other.best_;
      best_slot_ = other.best_slot_;
      pending_ = std::move(other.pending_);
      pending_view_ = std::move(other.pending_view_);
      finished_ = other.finished_;
      empty_tree_ = other.empty_tree_;
      node_tests_ = other.node_tests_;
      primitive_tests_ = other.primitive_tests_;
      filter_calls_ = other.filter_calls_;
      last_work_ = other.last_work_;
      if (other.engine_ready_) {
        new (&engine_storage_) Engine(std::move(other.engine()));
        engine_ready_ = true;
        other.engine().~Engine();
        other.engine_ready_ = false;
      }
      other.pending_.clear();
      other.pending_view_.clear();
      other.best_ = Intersection<Float, Primitive>();
      other.status_ = DeferredStatus::Miss;
      other.finished_ = true;
      other.last_work_ = 0;
    }
    return *this;
  }

  ~DeferredTraverser() { destroyEngine(); }

  //! Performs at most @p budget units of geometry work.
  //!
  //! One unit is one node AABB check or one intersector invocation; a
  //! filter call is not counted.  Budget zero performs no work.  Once the
  //! query has finished, repeated calls perform and report no work.
  //! \param budget The maximum number of work units.
  //! \return The query status after advancing.
  DeferredStatus advance(std::size_t budget) {
    last_work_ = 0;

    if (finished_) {
      return status_;
    }

    if (budget == 0) {
      return status_;
    }

    ensureEngine();

    const uint64_t nodes_before = engine().nodeTests();
    const uint64_t primitives_before = engine().primitiveTests();

    Visitor visitor(*this);
    const std::size_t work = engine().advance(budget, visitor);

    node_tests_ += engine().nodeTests() - nodes_before;
    primitive_tests_ += engine().primitiveTests() - primitives_before;
    last_work_ = work;

    refresh();
    return status_;
  }

  //! The current query status.
  DeferredStatus status() const noexcept { return status_; }

  //! The number of work units performed by the most recent @ref advance.
  std::size_t last_work() const noexcept { return last_work_; }

  //! The work counters accumulated over the life of the query.
  DeferredStats stats() const noexcept {
    DeferredStats result;
    result.node_tests = node_tests_;
    result.primitive_tests = primitive_tests_;
    result.filter_calls = filter_calls_;
    return result;
  }

  //! The outstanding candidate records, owned by this query.
  //! The returned vector is valid until the next call that can change the
  //! pending set (advance or resolve).
  const std::vector<PendingHit<Float, Primitive>>& pending() const noexcept { return pending_view_; }

  //! Resolves an outstanding candidate.
  //! \param ticket The ticket of a candidate belonging to this query.
  //! \param accept True to make the candidate visible, false to reject it.
  //! \return True when the ticket was valid for this query, false for a
  //! ticket from another query, a repeated ticket, or a cancelled/settled
  //! ticket.  On false the query state is unchanged.
  bool resolve(uint64_t ticket, bool accept) {
    if (ticket == 0) {
      return false;
    }

    std::size_t index = pending_.size();
    for (std::size_t i = 0; i < pending_.size(); ++i) {
      if (pending_[i].ticket == ticket) {
        index = i;
        break;
      }
    }
    if (index == pending_.size()) {
      return false;
    }

    const Pending record = pending_[index];
    pending_.erase(pending_.begin() + static_cast<std::ptrdiff_t>(index));
    syncPendingView();

    if (accept) {
      acceptCandidate(record.intersection, record.slot);
    }
    refresh();
    return true;
  }

  //! Copies the final visible hit into @p out.
  //! \return True only in the @ref DeferredStatus::Hit state; otherwise
  //! false and @p out is left untouched.
  bool result(Intersection<Float, Primitive>& out) const {
    if (status_ != DeferredStatus::Hit) {
      return false;
    }
    out = best_;
    return true;
  }
};

}  // namespace FastBVH
