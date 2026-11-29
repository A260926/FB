// Copyright 2022 The Manifold Authors.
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
#include <condition_variable>
#include <mutex>

#include "manifold/manifold.h"
#include "utils.h"

namespace manifold {

enum class CsgNodeType { Union, Intersection, Difference, Leaf };

class CsgLeafNode;
class EditableSession;
class EditableLeafNode;
struct SessionSnapshot;

class CsgNode : public std::enable_shared_from_this<CsgNode> {
 public:
  virtual std::shared_ptr<CsgLeafNode> ToLeafNode(
      ExecutionContext::Impl* ctx = nullptr) const = 0;
  virtual std::shared_ptr<CsgNode> Transform(const mat3x4& m) const = 0;
  virtual CsgNodeType GetNodeType() const = 0;
  /// True for EditableLeafNode: a leaf that resolves through a live
  /// EditableSession snapshot instead of owning a mesh.
  virtual bool IsEditableLeaf() const { return false; }
  /// O(1): whether this node's DAG contains at least one editable leaf.
  virtual bool HasEditableLeaf() const { return false; }
  /// Identity of the EditableSession owning the editable leaves in this DAG,
  /// or nullptr for ordinary immutable nodes. Used to reject expressions that
  /// mix leaves from different sessions.
  virtual const void* EditableSessionKey() const { return nullptr; }
  /// The owning session itself, or nullptr on ordinary immutable nodes.
  virtual std::shared_ptr<EditableSession> EditableSessionPtr() const {
    return nullptr;
  }
  /// Count the leaves in the subtree rooted at this node. A CsgOpNode with
  /// a cached evaluation counts as a single leaf. Used for pre-pass progress
  /// denominator: a CSG tree with N leaves reduces to 1 result in N-1 ops.
  virtual size_t NumLeaves() const = 0;

  virtual std::shared_ptr<CsgNode> Boolean(
      const std::shared_ptr<CsgNode>& second, OpType op);

  std::shared_ptr<CsgNode> Translate(const vec3& t) const;
  std::shared_ptr<CsgNode> Scale(const vec3& s) const;
  std::shared_ptr<CsgNode> Rotate(double xDegrees = 0, double yDegrees = 0,
                                  double zDegrees = 0) const;
};

class CsgLeafNode final : public CsgNode {
 public:
  CsgLeafNode();
  CsgLeafNode(std::shared_ptr<const Manifold::Impl> pImpl_);
  CsgLeafNode(std::shared_ptr<const Manifold::Impl> pImpl_, mat3x4 transform_);
  // mutex_ is not copyable; snapshot the source under its lock.
  CsgLeafNode(const CsgLeafNode& other);

  std::shared_ptr<const Manifold::Impl> GetImpl() const;

  std::shared_ptr<CsgLeafNode> ToLeafNode(
      ExecutionContext::Impl* ctx = nullptr) const override;

  std::shared_ptr<CsgNode> Transform(const mat3x4& m) const override;

  CsgNodeType GetNodeType() const override;

  size_t NumLeaves() const override { return 1; }

  static std::shared_ptr<CsgLeafNode> Compose(
      const std::vector<std::shared_ptr<CsgLeafNode>>& nodes);

  // Returns the bounding box without triggering eager transform application.
  // This is more efficient for overlap checks when we don't need the full mesh.
  Box GetBoundingBox() const;

  // Returns the number of vertices without triggering eager transform.
  size_t NumVert() const;

 private:
  mutable std::shared_ptr<const Manifold::Impl> pImpl_;
  mutable mat3x4 transform_ = la::identity;
  // Lazy realization mutates these through const accessors on a shared node,
  // so every access takes mutex_.
  mutable std::mutex mutex_;
};

class CsgOpNode final : public CsgNode {
 public:
  CsgOpNode();

  CsgOpNode(const std::vector<std::shared_ptr<CsgNode>>& children, OpType op);

  std::shared_ptr<CsgNode> Boolean(const std::shared_ptr<CsgNode>& second,
                                   OpType op) override;

  std::shared_ptr<CsgNode> Transform(const mat3x4& m) const override;

  std::shared_ptr<CsgLeafNode> ToLeafNode(
      ExecutionContext::Impl* ctx = nullptr) const override;

  CsgNodeType GetNodeType() const override;

  size_t NumLeaves() const override;

  // O(1): true when this node's DAG contains at least one EditableLeafNode.
  // Computed at construction, so the native immutable fast path pays nothing.
  bool HasEditableLeaf() const override { return hasEditable_; }

  const void* EditableSessionKey() const override { return sessionKey_; }
  std::shared_ptr<EditableSession> EditableSessionPtr() const override {
    return session_;
  }

  // Editable nodes keep their exact child boundary (no flattening) and use the
  // generation-keyed editable caches instead of the single native cache_.
  bool IsEditable() const { return editable_; }

  // Exact cache key: the versions of every editable operand reachable from
  // this node, in handle order. A node's reachable handle set is structurally
  // fixed, so two generations key equal iff no reachable operand changed -
  // replacing an unrelated leaf leaves every key untouched.
  using EditableCacheKey = std::vector<std::pair<size_t, uint64_t>>;

  // Look up a materialized, *untransformed* result for the given subtree
  // operand-version key. Returns nullptr on a miss.
  std::shared_ptr<CsgLeafNode> EditableCacheLookup(
      const EditableCacheKey& key) const;
  // Claim the right to evaluate `key`. Returns true exactly once per key: the
  // caller must then compute the result and publish it with
  // EditableCachePublish (or EditableCacheAbort on failure). Other callers
  // block until a result is published, then see a miss and should re-check the
  // ordinary lookup. This is what makes one node evaluate at most once per
  // generation, even with concurrent readers.
  bool EditableCacheBegin(const EditableCacheKey& key) const;
  // Publish a materialized, untransformed result. An entry for the same key is
  // never overwritten, so a stale older-generation evaluation can never clobber
  // a newer-generation result. The table is shared between transform copies of
  // the same logical node.
  void EditableCachePublish(const EditableCacheKey& key,
                            std::shared_ptr<CsgLeafNode> leaf) const;
  // Drop an in-flight claim after a failed evaluation and wake any waiters.
  void EditableCacheAbort(const EditableCacheKey& key) const;

  // Accessors used exclusively by the editable evaluator in editable_csg.cpp.
  OpType EditableOpType() const { return op_; }
  mat3x4 EditableTransform() const { return transform_; }
  std::vector<std::shared_ptr<CsgNode>> EditableChildren() const {
    auto guard = impl_.GetGuard();
    return *guard;
  }

  ~CsgOpNode();

 private:
  struct EditableCacheEntry {
    EditableCacheKey key;
    std::shared_ptr<CsgLeafNode> leaf;
    // false while one thread is evaluating this key; readers wait on cv for it
    // to become true (or for the claim to be aborted and the entry removed).
    bool ready = false;
  };
  struct EditableCacheTable {
    std::mutex mutex;
    std::condition_variable cv;
    std::vector<EditableCacheEntry> entries;
  };

  mutable ConcurrentSharedPtr<std::vector<std::shared_ptr<CsgNode>>> impl_ =
      ConcurrentSharedPtr<std::vector<std::shared_ptr<CsgNode>>>({});
  OpType op_;
  mat3x4 transform_ = la::identity;
  // the following fields are for lazy evaluation, so they are mutable
  mutable std::shared_ptr<CsgLeafNode> cache_ = nullptr;
  bool hasEditable_ = false;
  bool editable_ = false;
  // Session identity cached at construction: enables O(1) cross-session
  // mixing checks and O(1) snapshot pinning from any root of the live DAG.
  const void* sessionKey_ = nullptr;
  std::shared_ptr<EditableSession> session_;
  // Shared (via shared_ptr) so Translate/Rotate/Transform copies of one node
  // reuse the same boolean evaluations.
  std::shared_ptr<EditableCacheTable> editableCache_;
};

}  // namespace manifold
