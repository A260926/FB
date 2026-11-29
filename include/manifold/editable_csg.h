// Copyright 2026 The Manifold Authors.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#pragma once
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "manifold/manifold.h"

namespace manifold {

/**
 * @brief A CSG session whose leaf operands can be replaced in place while the
 * boolean expressions built over them keep following the operands.
 *
 * Manifolds returned by Leaf() are ordinary Manifold values: they take part in
 * every existing operation (`+`, `-`, `^`, Boolean, BatchBoolean, Compose and
 * the affine transforms). Unlike ordinary leaves, however, they remain *live*:
 * the DAG remembers which session operand they reference, so when Commit()
 * replaces that operand the next Read() re-evaluates only the boolean nodes
 * whose transitive inputs changed, reusing cached results for every unrelated
 * branch. Multiple roots that share a sub-expression share its evaluated
 * result, and each boolean node is actually evaluated at most once per
 * generation.
 *
 * A Read() pins one whole generation up front: topology, positions, property
 * vertices, runOriginalID, runTransform and faceID all come from that same
 * operand generation. The Snapshot's value is an ordinary immutable Manifold
 * and stays valid independently of later commits, other reads, or the
 * destruction of the EditableCSG.
 *
 * Live leaves from different EditableCSG instances can never be combined into
 * one expression; doing so throws std::invalid_argument.
 */
class EditableCSG {
 public:
  /// The result of a Read(): the pinned generation and an immutable,
  /// independently owned Manifold for that generation.
  struct Snapshot {
    uint64_t revision;
    Manifold value;
  };

  EditableCSG();
  ~EditableCSG();

  // A session owns a shared, mutation-bearing state; copying one handle is
  // intentionally unavailable, moving is fine.
  EditableCSG(const EditableCSG&) = delete;
  EditableCSG& operator=(const EditableCSG&) = delete;
  EditableCSG(EditableCSG&&) noexcept;
  EditableCSG& operator=(EditableCSG&&) noexcept;

  /**
   * @brief Registers a materialized, ordinary Manifold as a replaceable
   * operand.
   *
   * Add never replaces an existing operand, never advances the revision and
   * the returned handle is never reused later. Empty Manifolds are legal;
   * error-state, non-finite, or live (editable) inputs throw
   * std::invalid_argument.
   */
  size_t Add(const Manifold& operand);

  /**
   * @brief Returns a live Manifold referencing operand `handle`.
   *
   * The result participates directly in all existing boolean and affine
   * operations. An unknown handle throws std::invalid_argument.
   */
  Manifold Leaf(size_t handle) const;

  /**
   * @brief Atomically replaces several operands.
   *
   * The whole batch is validated before anything changes: unknown handles,
   * repeated handles, error-state, non-finite or live replacement values all
   * throw std::invalid_argument and leave the current generation untouched.
   * A non-empty successful commit increments the revision (initial revision
   * is 0); an empty commit is a no-op and returns the current revision.
   */
  uint64_t Commit(const std::vector<std::pair<size_t, Manifold>>& replacements);

  /**
   * @brief Cumulative number of boolean operation-node evaluations actually
   * performed inside the live graph.
   *
   * One count per boolean node per generation it is evaluated in. Pure leaf
   * reads and affine transforms are not counted, and a node whose result is
   * cached for the generation is not counted again, even when reached through
   * several roots or transform copies.
   */
  uint64_t EvaluationCount() const;

  /**
   * @brief Materializes a live expression against one pinned generation.
   *
   * The generation is fixed before any geometry is computed, so every boolean
   * in the DAG sees the same consistent operand set. The returned Snapshot
   * owns an ordinary immutable Manifold that is unaffected by later commits,
   * reads or session destruction.
   */
  Snapshot Read(const Manifold& live) const;

 private:
  // Validates an Add/Commit input and returns its materialized Impl. Needs
  // Manifold's private node access, hence a member (Manifold befriends
  // EditableCSG).
  static std::shared_ptr<Manifold::Impl> ValidateMaterialized(
      const Manifold& operand);

  std::shared_ptr<class EditableSession> session_;
};

}  // namespace manifold
