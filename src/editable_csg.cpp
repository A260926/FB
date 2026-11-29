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

#include "manifold/editable_csg.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_set>
#include <utility>

#include "editable_csg_internal.h"
#include "impl.h"

namespace manifold {

// ===========================================================================
// EditableSession
// ===========================================================================

size_t EditableSession::AddOperand(
    std::shared_ptr<const Manifold::Impl> impl) {
  std::lock_guard<std::mutex> lock(mutex_);
  const size_t handle = operands_.size();
  operands_.push_back(std::move(impl));
  versions_.push_back(0);
  return handle;
}

uint64_t EditableSession::Commit(
    const std::vector<
        std::pair<size_t, std::shared_ptr<const Manifold::Impl>>>&
        replacements) {
  if (replacements.empty()) {
    std::lock_guard<std::mutex> lock(mutex_);
    return revision_;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  // Range-check the whole batch before touching anything.
  for (const auto& replacement : replacements) {
    if (replacement.first >= operands_.size())
      throw std::invalid_argument(
          "EditableCSG::Commit: unknown operand handle");
  }
  for (const auto& replacement : replacements) {
    operands_[replacement.first] = replacement.second;
    ++versions_[replacement.first];
  }
  return ++revision_;
}

size_t EditableSession::OperandCount() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return operands_.size();
}

std::shared_ptr<const SessionSnapshot> EditableSession::PinRevision() const {
  std::lock_guard<std::mutex> lock(mutex_);
  auto snapshot = std::make_shared<SessionSnapshot>();
  snapshot->revision = revision_;
  snapshot->operands = operands_;
  snapshot->versions = versions_;
  return snapshot;
}

// ===========================================================================
// EditableLeafNode
// ===========================================================================

std::shared_ptr<CsgLeafNode> EditableLeafNode::Resolve(
    const SessionSnapshot& snapshot) const {
  if (handle_ >= snapshot.operands.size())
    throw std::invalid_argument(
        "EditableCSG: live leaf references an operand absent from the pinned "
        "generation");
  auto impl = snapshot.operands[handle_];
  if (transform_ == mat3x4(la::identity))
    return std::make_shared<CsgLeafNode>(impl);
  return std::make_shared<CsgLeafNode>(impl, transform_);
}

std::shared_ptr<CsgLeafNode> EditableLeafNode::ToLeafNode(
    ExecutionContext::Impl*) const {
  // A leaf read on its own still pins the current generation first, so the
  // returned mesh reflects one committed state rather than racing a commit.
  auto snapshot = session_->PinRevision();
  return Resolve(*snapshot);
}

std::shared_ptr<CsgNode> EditableLeafNode::Transform(const mat3x4& m) const {
  // Affine stays deferred and composes: no geometry is touched, and every
  // transform copy keeps referencing the same session operand.
  return std::make_shared<EditableLeafNode>(session_, handle_,
                                            m * Mat4(transform_));
}

bool EditableLeafNode::IsEditableLeaf() const { return true; }
bool EditableLeafNode::HasEditableLeaf() const { return true; }
const void* EditableLeafNode::EditableSessionKey() const {
  return session_.get();
}
std::shared_ptr<EditableSession> EditableLeafNode::EditableSessionPtr() const {
  return session_;
}

// ===========================================================================
// Live DAG evaluation
// ===========================================================================

namespace {

// Native finalize semantics, reused verbatim (see CsgOpNode::ToLeafNode in
// csg_tree.cpp): disjoint Compose inside BatchUnion, heap-ordered
// BatchBoolean for unions/intersections, and head-minus-union-of-tails for
// subtraction so the difference order is unchanged.
std::shared_ptr<CsgLeafNode> EvaluateOpChildren(
    OpType op, std::vector<std::shared_ptr<CsgLeafNode>> leaves,
    ExecutionContext::Impl* ctx) {
  switch (op) {
    case OpType::Add:
      return BatchUnion(leaves, ctx);
    case OpType::Intersect:
      return BatchBoolean(OpType::Intersect, leaves, ctx);
    case OpType::Subtract: {
      if (leaves.empty()) return std::make_shared<CsgLeafNode>();
      if (leaves.size() == 1) return leaves.front();
      std::vector<std::shared_ptr<CsgLeafNode>> positive{leaves.front()};
      std::vector<std::shared_ptr<CsgLeafNode>> negative(
          leaves.begin() + 1, leaves.end());
      auto positiveUnion = BatchUnion(positive, ctx);
      auto negativeUnion = BatchUnion(negative, ctx);
      return SimpleBoolean(*positiveUnion->GetImpl(),
                           *negativeUnion->GetImpl(), OpType::Subtract, ctx);
    }
  }
  return std::make_shared<CsgLeafNode>();
}

}  // namespace

std::shared_ptr<CsgLeafNode> EditableEvaluateNode(
    const std::shared_ptr<const CsgNode>& node,
    const SessionSnapshot& snapshot, EditableSession* session,
    ExecutionContext::Impl* ctx, CsgOpNode::EditableCacheKey& key) {
  // Live leaf: resolve against the already pinned generation. Never cached
  // here - resolution is an O(1) shared_ptr wrap and affine transforms stay
  // deferred, so leaf reads never count as boolean evaluations.
  if (node->IsEditableLeaf()) {
    const auto& leaf = static_cast<const EditableLeafNode&>(*node);
    key.emplace_back(leaf.Handle(), snapshot.versions.at(leaf.Handle()));
    return leaf.Resolve(snapshot);
  }

  if (node->GetNodeType() == CsgNodeType::Leaf) {
    // Ordinary materialized leaf (including an immutable subtree that was
    // collapsed into one before meeting a live leaf). Its geometry is fixed;
    // just honor any deferred transform. It contributes no session dependency.
    return node->ToLeafNode(ctx);
  }

  const auto& op = static_cast<const CsgOpNode&>(*node);
  if (!op.IsEditable()) {
    // Immutable native subtree: evaluate through the native lazy path. It has
    // no session dependency, so it cannot invalidate any editable cache.
    return op.ToLeafNode(ctx);
  }

  // Editable op node. Recurse first and union the reachable operand versions;
  // the sorted, deduplicated (handle, version) list is this node's exact cache
  // key. It changes iff some transitive operand changed, so commits touching
  // unrelated leaves produce the same key and keep the cached result.
  auto children = op.EditableChildren();
  std::vector<std::shared_ptr<CsgLeafNode>> childLeaves;
  childLeaves.reserve(children.size());
  CsgOpNode::EditableCacheKey merged;
  for (const auto& child : children) {
    CsgOpNode::EditableCacheKey childKey;
    childLeaves.push_back(EditableEvaluateNode(
        child, snapshot, session, ctx, childKey));
    merged.insert(merged.end(), childKey.begin(), childKey.end());
  }
  std::sort(merged.begin(), merged.end());
  merged.erase(std::unique(merged.begin(), merged.end()), merged.end());
  key = std::move(merged);

  if (auto hit = op.EditableCacheLookup(key)) return hit;
  if (!op.EditableCacheBegin(key)) {
    // Another thread won the claim for this generation and has now published;
    // re-check. (It may also have aborted, in which case we evaluate below.)
    if (auto hit = op.EditableCacheLookup(key)) return hit;
  }

  std::shared_ptr<CsgLeafNode> result;
  try {
    result = EvaluateOpChildren(op.EditableOpType(), std::move(childLeaves),
                                ctx);
  } catch (...) {
    op.EditableCacheAbort(key);
    throw;
  }

  if (result->GetImpl()->status_ == Manifold::Error::Cancelled) {
    // Cancellation is specific to this read's context: don't poison the
    // generation, so a later non-cancelled read re-evaluates normally.
    op.EditableCacheAbort(key);
    return result;
  }

  // One actual completed boolean evaluation of this node in this generation.
  session->IncrementEvaluationCount();
  op.EditableCachePublish(key, result);

  // The cache holds the *untransformed* result (so transform copies share it);
  // this node's own deferred affine is applied to the returned leaf only.
  const mat3x4 transform = op.EditableTransform();
  if (transform != mat3x4(la::identity))
    result = std::static_pointer_cast<CsgLeafNode>(result->Transform(transform));
  return result;
}

std::shared_ptr<CsgLeafNode> EditableEvaluateOp(
    const CsgOpNode& root, ExecutionContext::Impl* ctx) {
  auto session = root.EditableSessionPtr();
  if (!session)
    throw std::invalid_argument(
        "EditableCSG: editable op node lost its session");
  // Pin the generation before any node is touched, so the entire DAG - across
  // every shared root and sub-node reached below - sees one operand state.
  auto snapshot = session->PinRevision();
  CsgOpNode::EditableCacheKey key;
  std::shared_ptr<const CsgNode> rootNode =
      std::static_pointer_cast<const CsgNode>(root.shared_from_this());
  // EditableEvaluateNode already applies every node's deferred transform, so
  // nothing extra is needed here.
  return EditableEvaluateNode(rootNode, *snapshot, session.get(), ctx, key);
}

// ===========================================================================
// EditableCSG public API
// ===========================================================================

// Forces any deferred immutable expression to a materialized leaf and rejects
// everything an operand is not allowed to be: a live expression, an error
// state, or non-finite geometry. Empty meshes pass.
std::shared_ptr<Manifold::Impl> EditableCSG::ValidateMaterialized(
    const Manifold& manifold) {
  auto node = manifold.LoadPNode();
  if (node->IsEditableLeaf() || node->HasEditableLeaf())
    throw std::invalid_argument(
        "EditableCSG operands must be ordinary, materialized Manifolds and "
        "must not contain live operands");
  // Status() evaluates deferred native trees and surfaces their error state.
  if (manifold.Status() != Manifold::Error::NoError)
    throw std::invalid_argument(
        "EditableCSG rejects error-state Manifold operands");
  auto materialized = manifold.LoadPNode();
  auto leaf = std::static_pointer_cast<CsgLeafNode>(materialized);
  auto impl = leaf->GetImpl();
  // IsFinite() covers positions; scan the property channels too, since the
  // native MeshGL constructor treats any non-finite vertex property as
  // NonFiniteVertex. A NaN attribute must therefore be rejected here rather
  // than smuggled in through an already-constructed Manifold.
  if (!impl->IsFinite() ||
      !std::all_of(impl->properties_.begin(), impl->properties_.end(),
                   [](double v) { return std::isfinite(v); }))
    throw std::invalid_argument(
        "EditableCSG rejects non-finite Manifold operands");
  return std::const_pointer_cast<Manifold::Impl>(impl);
}

EditableCSG::EditableCSG() : session_(EditableSession::Create()) {}
EditableCSG::~EditableCSG() = default;
EditableCSG::EditableCSG(EditableCSG&&) noexcept = default;
EditableCSG& EditableCSG::operator=(EditableCSG&&) noexcept = default;

size_t EditableCSG::Add(const Manifold& operand) {
  auto impl = ValidateMaterialized(operand);
  return session_->AddOperand(std::move(impl));
}

Manifold EditableCSG::Leaf(size_t handle) const {
  if (handle >= session_->OperandCount())
    throw std::invalid_argument("EditableCSG::Leaf: unknown operand handle");
  auto node = std::make_shared<EditableLeafNode>(session_, handle);
  return Manifold(std::static_pointer_cast<CsgNode>(node));
}

uint64_t EditableCSG::Commit(
    const std::vector<std::pair<size_t, Manifold>>& replacements) {
  if (replacements.empty()) return session_->Commit({});

  std::unordered_set<size_t> seen;
  seen.reserve(replacements.size());
  std::vector<
      std::pair<size_t, std::shared_ptr<const Manifold::Impl>>>
      batch;
  batch.reserve(replacements.size());
  // Validate the entire batch first; any throw leaves the session untouched.
  for (const auto& replacement : replacements) {
    if (!seen.insert(replacement.first).second)
      throw std::invalid_argument(
          "EditableCSG::Commit: repeated operand handle in batch");
    batch.emplace_back(replacement.first,
                       ValidateMaterialized(replacement.second));
  }
  return session_->Commit(batch);
}

uint64_t EditableCSG::EvaluationCount() const {
  return session_->EvaluationCount();
}

EditableCSG::Snapshot EditableCSG::Read(const Manifold& live) const {
  auto node = live.LoadPNode();
  if (!node->HasEditableLeaf())
    throw std::invalid_argument(
        "EditableCSG::Read requires a live expression from this session");
  if (node->EditableSessionKey() !=
      static_cast<const void*>(session_.get()))
    throw std::invalid_argument(
        "EditableCSG::Read: expression belongs to a different session");

  // The generation is pinned before a single boolean is evaluated, and every
  // node reached below resolves against this exact snapshot; node transforms
  // are applied inside the evaluation as well.
  auto snapshot = session_->PinRevision();
  CsgOpNode::EditableCacheKey key;
  auto leaf = EditableEvaluateNode(node, *snapshot, session_.get(), nullptr,
                                   key);
  // The returned Manifold wraps an independent materialized leaf; nothing the
  // session does later can reach it.
  return Snapshot{snapshot->revision,
                  Manifold(std::static_pointer_cast<CsgNode>(leaf))};
}

}  // namespace manifold
