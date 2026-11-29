#pragma once

#include <FastBVH/BVH.h>
#include <FastBVH/TraversalCore.h>

#include <cstddef>
#include <limits>

namespace FastBVH {

//! \brief Flags used to configure traverse() method of the BVH.
enum TraverserFlags {
  //! If any intersection exists, return immediately. The Intersection data is not populated.
  OnlyTestOcclusion = 1 << 0,
};

//! \brief Used for traversing a BVH and checking for ray-primitive intersections.
//! \tparam Float The floating point type used by vector components.
//! \tparam Primitive The type of the primitive that the BVH was made with.
//! \tparam Intersector The type of the primitive intersector.
//! \tparam Flags The flags which configure traversal. See @ref TraverserFlags. By default, no flags are active.
template <typename Float, typename Primitive, typename Intersector, TraverserFlags Flags = TraverserFlags(0)>
class Traverser final {
  //! The BVH to be traversed.
  const BVH<Float, Primitive>& bvh;

  /// The ray-primitive intersector.
  Intersector intersector;

  //! Visitor used by the shared traversal engine for the synchronous query.
  //! It keeps the closest candidate and applies the historical distance
  //! window (-infinity, +infinity), which the deferred front-end replaces
  //! with an explicit closed window.
  class Visitor final {
    Intersection<Float, Primitive> best_;
    bool occlusion_;

   public:
    explicit Visitor(bool occlusion) noexcept : occlusion_(occlusion) {}

    bool should_stop() const noexcept { return occlusion_ && static_cast<bool>(best_); }

    Float upper_bound() const noexcept { return best_.t; }

    void on_hit(const Intersection<Float, Primitive>& candidate, uint32_t /* slot */) noexcept {
      best_ = closest(best_, candidate);
    }

    const Intersection<Float, Primitive>& best() const noexcept { return best_; }
  };

 public:
  //! Constructs a new BVH traverser.
  //! \param bvh_ The BVH to be traversed.
  constexpr Traverser(const BVH<Float, Primitive>& bvh_, const Intersector& intersector_) noexcept
      : bvh(bvh_), intersector(intersector_) {}
  //! Traces a single ray throughout the BVH, getting the closest intersection.
  //! \param ray The ray to be traced.
  //! \return An intersection instance.
  //! It may or may not be valid, based on whether or not the ray made a collision.
  Intersection<Float, Primitive> traverse(const Ray<Float>& ray) const {
    // Preserve the historical window: any finite scale reported by the
    // intersector is a valid candidate, regardless of its sign.
    const Float no_min = -std::numeric_limits<Float>::infinity();
    const Float no_max = std::numeric_limits<Float>::infinity();

    TraversalCore::Engine<Float, Primitive, Intersector> engine(bvh, intersector, ray, no_min, no_max);

    Visitor visitor((Flags & TraverserFlags::OnlyTestOcclusion) != 0);

    // Run to completion.  Each unit of work is one box test or one
    // intersector call; a generous budget keeps this loop from being the
    // limiting factor while still making all progress observable.
    while (visitor.should_stop() == false) {
      const std::size_t work = engine.advance(~std::size_t(0), visitor);
      if (work == 0) {
        break;
      }
    }

    return visitor.best();
  }
};

}  // namespace FastBVH
