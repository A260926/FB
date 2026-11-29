#pragma once

#include <FastBVH/BVH.h>
#include <FastBVH/BBox.h>
#include <FastBVH/Intersection.h>
#include <FastBVH/Ray.h>

#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace FastBVH {

//! \brief Implementation details shared by the synchronous and the
//! deferred traversal front-ends.
namespace TraversalCore {

//! \brief A lower-bound entry of the not-yet-tested part of the tree.
//! \tparam Float The floating point type of the bounding boxes.
template <typename Float>
struct NodeFrame final {
  //! The index of the node in the flattened tree.
  uint32_t node;

  //! A lower bound on the scale at which the node can be entered.
  //! This is inherited from the parent, so it can be used to discard
  //! frames without touching the node's box at all.
  Float bound;
};

//! \brief A robust ray/box overlap test on a closed parameter window.
//!
//! The production AABB routine (BBox::intersect) multiplies by the
//! reciprocal direction.  For an axis-parallel component that is exactly
//! zero this forms 0 * inf, which is not a useful result.  This routine
//! divides instead, and treats positive and negative zero as the same
//! (parallel) direction.  Both endpoints of the window are inclusive.
//!
//! \param box The box to test.
//! \param ray The ray to test.
//! \param window_min The smallest accepted scale.
//! \param window_max The largest accepted scale.
//! \param t_enter Receives the clipped entry scale.
//! \param t_exit Receives the clipped exit scale.
//! \return True when the box overlaps the window, false otherwise.
template <typename Float>
bool intersectBox(const BBox<Float>& box, const Ray<Float>& ray, Float window_min, Float window_max, Float* t_enter,
                  Float* t_exit) noexcept {
  Float t0 = window_min;
  Float t1 = window_max;

  for (unsigned axis = 0; axis < 3; ++axis) {
    const Float origin = ray.o[axis];
    const Float direction = ray.d[axis];
    const Float lo = box.min[axis];
    const Float hi = box.max[axis];

    // A component-wise zero direction is parallel to the slab.  Comparing
    // with zero also catches negative zero.
    if (direction == Float(0)) {
      if (origin < lo || origin > hi) {
        return false;
      }
      continue;
    }

    Float axis_near = (lo - origin) / direction;
    Float axis_far = (hi - origin) / direction;
    if (axis_near > axis_far) {
      std::swap(axis_near, axis_far);
    }

    if (axis_near > t0) {
      t0 = axis_near;
    }
    if (axis_far < t1) {
      t1 = axis_far;
    }
    if (t0 > t1) {
      return false;
    }
  }

  if (t0 > t1) {
    return false;
  }

  *t_enter = t0;
  *t_exit = t1;
  return true;
}

//! \brief Produces a process-wide unique, non-zero ticket value.
//! A function-local static in an inline function has one instance even
//! when the header is included from multiple translation units.
inline uint64_t allocateTicket() noexcept {
  static std::atomic<uint64_t> counter(0);
  uint64_t ticket = counter.fetch_add(1, std::memory_order_relaxed) + 1;
  // Ticket zero is reserved to mean "not a ticket".  The wrap-around case
  // is astronomically unlikely, but keep the contract exact anyway.
  if (ticket == 0) {
    ticket = counter.fetch_add(1, std::memory_order_relaxed) + 1;
  }
  return ticket;
}

//! \brief The shared incremental node/leaf traversal engine.
//!
//! The engine only ever performs two kinds of work: one node box test, or
//! one intersector invocation on a leaf slot.  It never restarts, never
//! enumerates intersections up front, and keeps its frontier in a growable
//! vector, so tree depth is not limited by the historical 64-entry stack.
//!
//! A visitor supplies the current accepted upper bound, learns about
//! candidates, and can ask traversal to stop (the occlusion case).  The
//! engine calls the visitor only for finite candidates that lie inside the
//! closed parameter window.
//!
//! \tparam Float The floating point type.
//! \tparam Primitive The primitive type stored by the BVH.
//! \tparam Intersector The ray/primitive intersector type.
template <typename Float, typename Primitive, typename Intersector>
class Engine final {
 public:
  //! Constructs an engine over a BVH.  No geometry is touched here.
  Engine(const BVH<Float, Primitive>& bvh, Intersector intersector, const Ray<Float>& ray, Float window_min,
         Float window_max) noexcept
      : nodes_(bvh.getNodes()),
        primitives_(bvh.getPrimitives()),
        intersector_(std::move(intersector)),
        ray_(ray),
        window_min_(window_min),
        window_max_(window_max) {
    if (nodes_.size() != 0 && primitives_.size() != 0) {
      NodeFrame<Float> root;
      root.node = 0;
      root.bound = window_min;
      frontier_.push_back(root);
    }
  }

  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;
  Engine(Engine&&) noexcept = default;
  Engine& operator=(Engine&&) noexcept = default;

  //! Performs at most @p budget units of geometry work.
  //! \return The number of units actually performed.
  template <typename Visitor>
  std::size_t advance(std::size_t budget, Visitor& visitor) {
    std::size_t work = 0;

    while (work < budget) {
      if (visitor.should_stop()) {
        break;
      }

      const Float upper = visitor.upper_bound();

      if (leaf_active_) {
        if (leaf_bound_ > upper || leaf_next_ >= leaf_count_) {
          leaf_active_ = false;
          continue;
        }

        const uint32_t slot = leaf_start_ + leaf_next_;
        ++leaf_next_;

        Intersection<Float, Primitive> candidate = intersector_(primitives_[slot], ray_);
        ++work;
        ++primitive_tests_;

        if (candidate && std::isfinite(candidate.t) && candidate.t >= window_min_ && candidate.t <= window_max_) {
          visitor.on_hit(candidate, slot);
        }

        if (leaf_next_ >= leaf_count_) {
          leaf_active_ = false;
        }
        continue;
      }

      // Find the next node frame that can still contribute.  Frames whose
      // inherited lower bound is already above the accepted upper bound are
      // discarded without testing their box.
      bool consumed = false;
      while (!frontier_.empty()) {
        const NodeFrame<Float> frame = frontier_.back();
        frontier_.pop_back();

        if (frame.bound > upper) {
          continue;
        }

        const Node<Float>& node = nodes_[frame.node];

        // Empty leaves carry no geometry.  They do not even need a box test.
        if (node.isLeaf() && node.primitive_count == 0) {
          continue;
        }

        Float near = Float(0);
        Float far = Float(0);
        const bool hit = intersectBox(node.bbox, ray_, window_min_, window_max_, &near, &far);

        ++work;
        ++node_tests_;
        consumed = true;

        if (!hit || near > upper) {
          break;
        }

        if (node.isLeaf()) {
          leaf_active_ = true;
          leaf_start_ = node.start;
          leaf_count_ = node.primitive_count;
          leaf_next_ = 0;
          leaf_bound_ = near;
        } else {
          // Push the farther child first so the nearer child is visited
          // first.  Both children are inside this node, therefore @p near
          // is a valid lower bound for either of them.
          const uint32_t left = frame.node + 1;
          const uint32_t right = frame.node + node.right_offset;

          NodeFrame<Float> right_frame;
          right_frame.node = right;
          right_frame.bound = near;
          frontier_.push_back(right_frame);

          NodeFrame<Float> left_frame;
          left_frame.node = left;
          left_frame.bound = near;
          frontier_.push_back(left_frame);
        }
        break;
      }

      if (!consumed) {
        break;
      }
    }

    return work;
  }

  //! Indicates whether any geometry work remains for the given accepted
  //! upper bound.  Frames/leaves that cannot possibly beat that bound do
  //! not count as remaining work.
  bool hasWork(Float upper) const {
    if (leaf_active_ && leaf_next_ < leaf_count_ && !(leaf_bound_ > upper)) {
      return true;
    }

    for (std::size_t i = 0; i < frontier_.size(); ++i) {
      const NodeFrame<Float>& frame = frontier_[i];
      if (frame.bound > upper) {
        continue;
      }
      const Node<Float>& node = nodes_[frame.node];
      if (node.isLeaf() && node.primitive_count == 0) {
        continue;
      }
      return true;
    }

    return false;
  }

  //! The number of node AABB checks performed so far.
  uint64_t nodeTests() const noexcept { return node_tests_; }

  //! The number of intersector invocations performed so far.
  uint64_t primitiveTests() const noexcept { return primitive_tests_; }

 private:
  ConstIterable<Node<Float>> nodes_;
  ConstIterable<Primitive> primitives_;
  Intersector intersector_;
  Ray<Float> ray_;
  Float window_min_;
  Float window_max_;
  std::vector<NodeFrame<Float>> frontier_;

  bool leaf_active_ = false;
  uint32_t leaf_start_ = 0;
  uint32_t leaf_count_ = 0;
  uint32_t leaf_next_ = 0;
  Float leaf_bound_ = Float(0);

  uint64_t node_tests_ = 0;
  uint64_t primitive_tests_ = 0;
};

}  // namespace TraversalCore

}  // namespace FastBVH
