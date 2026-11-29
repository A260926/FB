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

// Internal machinery for manifold::EditableCSG (see the public header
// include/manifold/editable_csg.h). Everything here is an implementation
// detail of the serial CPU backend: user code only ever sees ordinary
// manifold::Manifold values built on top of these nodes.
//
// The design keeps the native lazy CSG tree (CsgLeafNode / CsgOpNode in
// csg_tree.h) as the only boolean engine. Editable CSG adds one new leaf node
// (a live reference into an EditableSession) and one mode on CsgOpNode. In
// that mode the node's boundary is never flattened away and its materialized
// result is cached against the *versions of the operands in its own subtree*,
// not against the global revision: replacing an unrelated leaf therefore
// never invalidates it, while replacing a transitive input does.

#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "csg_tree.h"

namespace manifold {

class EditableSession;
class EditableLeafNode;

// An immutable, shared, generation-pinned view of every operand of one
// session. A Read takes one of these before touching any node, so a whole
// expression evaluation - across every shared root and sub-node - sees a
// single consistent operand generation even while a commit thread advances
// the session concurrently.
struct SessionSnapshot {
  uint64_t revision = 0;
  // Parallel arrays: operands[i] is the materialized value of handle i at
  // versions[i]. Versions only increase, and only for replaced operands.
  std::vector<std::shared_ptr<const Manifold::Impl>> operands;
  std::vector<uint64_t> versions;
};

// Shared state of one EditableCSG. Held by shared_ptr so that live leaf nodes
// (and therefore live expressions) keep working after the EditableCSG object
// that created them has been destroyed; they keep reading the last committed
// state.
class EditableSession : public std::enable_shared_from_this<EditableSession> {
 public:
  static std::shared_ptr<EditableSession> Create() {
    return std::shared_ptr<EditableSession>(new EditableSession());
  }

  // Appends one materialized operand. Never reuses a retired handle and does
  // not advance the revision.
  size_t AddOperand(std::shared_ptr<const Manifold::Impl> impl);

  // Validates the whole batch first; on any invalid entry throws
  // std::invalid_argument and leaves every operand, version and the revision
  // untouched. A non-empty successful commit bumps the revision and bumps the
  // per-operand version of every replaced handle; an empty commit is a no-op.
  uint64_t Commit(const std::vector<
                  std::pair<size_t, std::shared_ptr<const Manifold::Impl>>>&
                      replacements);

  size_t OperandCount() const;

  // Cumulative count of boolean op-node evaluations actually performed inside
  // the live graph (one per op-node per cache miss). Leaf reads and affine
  // transforms are never counted.
  uint64_t EvaluationCount() const {
    return evalCount_.load(std::memory_order_relaxed);
  }
  void IncrementEvaluationCount() {
    evalCount_.fetch_add(1, std::memory_order_relaxed);
  }

  // Pins the current generation. Cheap O(operands) shared_ptr copy; no heavy
  // state is duplicated.
  std::shared_ptr<const SessionSnapshot> PinRevision() const;

 private:
  EditableSession() = default;

  mutable std::mutex mutex_;
  std::vector<std::shared_ptr<const Manifold::Impl>> operands_;
  std::vector<uint64_t> versions_;
  uint64_t revision_ = 0;
  std::atomic<uint64_t> evalCount_{0};
};

// A live CSG leaf: instead of owning a mesh, it names an operand handle in an
// EditableSession. It is still a CsgNodeType::Leaf, so all existing boolean
// machinery accepts it, but it never caches a mesh itself - resolution always
// goes through a pinned SessionSnapshot.
class EditableLeafNode final : public CsgNode {
 public:
  EditableLeafNode(std::shared_ptr<EditableSession> session, size_t handle,
                   mat3x4 transform = la::identity)
      : session_(std::move(session)), handle_(handle), transform_(transform) {}

  std::shared_ptr<CsgLeafNode> ToLeafNode(
      ExecutionContext::Impl* ctx = nullptr) const override;
  std::shared_ptr<CsgNode> Transform(const mat3x4& m) const override;
  CsgNodeType GetNodeType() const override { return CsgNodeType::Leaf; }
  size_t NumLeaves() const override { return 1; }
  bool IsEditableLeaf() const override;
  bool HasEditableLeaf() const override;
  const void* EditableSessionKey() const override;
  std::shared_ptr<EditableSession> EditableSessionPtr() const override;

  size_t Handle() const { return handle_; }

  // Materializes this leaf against a generation already pinned by the caller.
  std::shared_ptr<CsgLeafNode> Resolve(const SessionSnapshot& snapshot) const;

 private:
  std::shared_ptr<EditableSession> session_;
  size_t handle_;
  mat3x4 transform_ = la::identity;
};

// Entry point used by CsgOpNode::ToLeafNode for an editable op node. Pins the
// current generation once, then evaluates the whole reachable DAG against it.
std::shared_ptr<CsgLeafNode> EditableEvaluateOp(
    const CsgOpNode& node, ExecutionContext::Impl* ctx);
// Evaluates any node against an explicitly pinned generation. The returned
// leaf is independent of the session's future commits. `key` receives the
// exact (handle, operand-version) set reachable from this node, which is the
// cache key for editable op nodes: it changes iff a reachable operand was
// replaced, so unrelated commits leave it bit-identical and keep the cache.
std::shared_ptr<CsgLeafNode> EditableEvaluateNode(
    const std::shared_ptr<const CsgNode>& node,
    const SessionSnapshot& snapshot, EditableSession* session,
    ExecutionContext::Impl* ctx, CsgOpNode::EditableCacheKey& key);

// Native boolean helpers defined in csg_tree.cpp. Reused verbatim by the
// editable evaluator so live graphs get exactly the native union/intersect/
// difference semantics, including the disjoint Compose fast path and the
// fixed difference ordering (head minus every tail operand).
std::shared_ptr<CsgLeafNode> SimpleBoolean(const Manifold::Impl& a,
                                           const Manifold::Impl& b, OpType op,
                                           ExecutionContext::Impl* ctx);
std::shared_ptr<CsgLeafNode> BatchBoolean(
    OpType operation, std::vector<std::shared_ptr<CsgLeafNode>>& results,
    ExecutionContext::Impl* ctx);
std::shared_ptr<CsgLeafNode> BatchUnion(
    std::vector<std::shared_ptr<CsgLeafNode>>& children,
    ExecutionContext::Impl* ctx);

}  // namespace manifold
