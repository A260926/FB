/**
 * Copyright (c) 2016-present, Facebook, Inc.
 * All rights reserved.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "loss.h"
#include "utils.h"

#include <cmath>
#include <cstring>

namespace fasttext {

namespace {

inline uint32_t floatBits(float f) {
  uint32_t u;
  std::memcpy(&u, &f, sizeof(u));
  return u;
}

inline float bitsFloat(uint32_t u) {
  float f;
  std::memcpy(&f, &u, sizeof(f));
  return f;
}

} // namespace

constexpr int64_t SIGMOID_TABLE_SIZE = 512;
constexpr int64_t MAX_SIGMOID = 8;
constexpr int64_t LOG_TABLE_SIZE = 512;

bool comparePairs(
    const std::pair<real, int32_t>& l,
    const std::pair<real, int32_t>& r) {
  return l.first > r.first;
}

real std_log(real x) {
  return std::log(x + 1e-5);
}

Loss::Loss(std::shared_ptr<Matrix>& wo) : wo_(wo) {
  t_sigmoid_.reserve(SIGMOID_TABLE_SIZE + 1);
  for (int i = 0; i < SIGMOID_TABLE_SIZE + 1; i++) {
    real x = real(i * 2 * MAX_SIGMOID) / SIGMOID_TABLE_SIZE - MAX_SIGMOID;
    t_sigmoid_.push_back(1.0 / (1.0 + std::exp(-x)));
  }

  t_log_.reserve(LOG_TABLE_SIZE + 1);
  for (int i = 0; i < LOG_TABLE_SIZE + 1; i++) {
    real x = (real(i) + 1e-5) / LOG_TABLE_SIZE;
    t_log_.push_back(std::log(x));
  }
}

real Loss::log(real x) const {
  if (x > 1.0) {
    return 0.0;
  }
  int64_t i = int64_t(x * LOG_TABLE_SIZE);
  return t_log_[i];
}

real Loss::sigmoid(real x) const {
  if (x < -MAX_SIGMOID) {
    return 0.0;
  } else if (x > MAX_SIGMOID) {
    return 1.0;
  } else {
    int64_t i =
        int64_t((x + MAX_SIGMOID) * SIGMOID_TABLE_SIZE / MAX_SIGMOID / 2);
    return t_sigmoid_[i];
  }
}

void Loss::predict(
    int32_t k,
    real threshold,
    Predictions& heap,
    Model::State& state) const {
  computeOutput(state);
  findKBest(k, threshold, heap, state.output);
  std::sort_heap(heap.begin(), heap.end(), comparePairs);
}

void Loss::findKBest(
    int32_t k,
    real threshold,
    Predictions& heap,
    const Vector& output) const {
  for (int32_t i = 0; i < output.size(); i++) {
    if (output[i] < threshold) {
      continue;
    }
    if (heap.size() == k && std_log(output[i]) < heap.front().first) {
      continue;
    }
    heap.push_back(std::make_pair(std_log(output[i]), i));
    std::push_heap(heap.begin(), heap.end(), comparePairs);
    if (heap.size() > k) {
      std::pop_heap(heap.begin(), heap.end(), comparePairs);
      heap.pop_back();
    }
  }
}

BinaryLogisticLoss::BinaryLogisticLoss(std::shared_ptr<Matrix>& wo)
    : Loss(wo) {}

real BinaryLogisticLoss::binaryLogistic(
    int32_t target,
    Model::State& state,
    bool labelIsPositive,
    real lr,
    bool backprop) const {
  real score = sigmoid(wo_->dotRow(state.hidden, target));
  if (backprop) {
    real alpha = lr * (real(labelIsPositive) - score);
    state.grad.addRow(*wo_, target, alpha);
    wo_->addVectorToRow(state.hidden, target, alpha);
  }
  if (labelIsPositive) {
    return -log(score);
  } else {
    return -log(1.0 - score);
  }
}

void BinaryLogisticLoss::computeOutput(Model::State& state) const {
  Vector& output = state.output;
  output.mul(*wo_, state.hidden);
  int32_t osz = output.size();
  for (int32_t i = 0; i < osz; i++) {
    output[i] = sigmoid(output[i]);
  }
}

OneVsAllLoss::OneVsAllLoss(std::shared_ptr<Matrix>& wo)
    : BinaryLogisticLoss(wo) {}

real OneVsAllLoss::forward(
    const std::vector<int32_t>& targets,
    int32_t /* we take all targets here */,
    Model::State& state,
    real lr,
    bool backprop) {
  real loss = 0.0;
  int32_t osz = state.output.size();
  for (int32_t i = 0; i < osz; i++) {
    bool isMatch = utils::contains(targets, i);
    loss += binaryLogistic(i, state, isMatch, lr, backprop);
  }

  return loss;
}

NegativeSamplingLoss::NegativeSamplingLoss(
    std::shared_ptr<Matrix>& wo,
    int neg,
    const std::vector<int64_t>& targetCounts)
    : BinaryLogisticLoss(wo), neg_(neg), negTable_() {
  const size_t n = targetCounts.size();
  if (n == 0) {
    return;
  }

  // Build a Walker/Vose alias table over weights sqrt(count). The old
  // implementation materialized an integer slot table, which rounded each
  // word's slot count (producing plateaus across nearby counts) and cost
  // ~10^7 * sizeof(int32_t) bytes. The alias table gives every word sampling
  // probability sqrt(count)/sum(sqrt(count)) with no per-word truncation, in
  // O(1) per draw and 8 bytes per word.
  //
  // The build is done in place in the same n-entry array used for sampling:
  // while queued, a slot holds {low 32: float weight, high 32: next index in
  // the small/large worklist}; once finalized it holds {low 32: threshold
  // floor(p*2^31), high 32: alias index}. Construction therefore has no
  // scratch arrays and its peak equals the steady-state size.
  constexpr float kOne = 1.0f;
  constexpr double kThreshScale = 2147483648.0; // 2^31
  constexpr uint32_t kNone = 0xFFFFFFFFu;
  constexpr uint32_t kFullThresh = 0x7FFFFFFFu; // always accepted

  double z = 0.0;
  for (size_t i = 0; i < n; i++) {
    if (targetCounts[i] > 0) {
      z += std::sqrt((double)targetCounts[i]);
    }
  }
  const double scale = z > 0.0 ? (double)n / z : 0.0;

  negTable_.resize(n);
  uint32_t smallHead = kNone;
  uint32_t largeHead = kNone;
  for (size_t i = 0; i < n; i++) {
    // If every count is zero there is no frequency signal left; fall back to
    // a uniform distribution rather than an all-zero table.
    float w = z > 0.0
        ? (float)(targetCounts[i] > 0
                      ? std::sqrt((double)targetCounts[i]) * scale
                      : 0.0)
        : 1.0f;
    if (w < kOne) {
      negTable_[i] = ((uint64_t)smallHead << 32) | floatBits(w);
      smallHead = (uint32_t)i;
    } else {
      negTable_[i] = ((uint64_t)largeHead << 32) | floatBits(w);
      largeHead = (uint32_t)i;
    }
  }

  while (smallHead != kNone && largeHead != kNone) {
    const uint32_t s = smallHead;
    smallHead = (uint32_t)(negTable_[s] >> 32);
    const uint32_t l = largeHead;
    largeHead = (uint32_t)(negTable_[l] >> 32);
    const float ws = bitsFloat((uint32_t)negTable_[s]);
    // Remaining weight of the donor above one. Rounding can make this
    // slightly negative when the donor was exactly 1; clamp for sanity.
    float wl = bitsFloat((uint32_t)negTable_[l]) - (kOne - ws);
    if (wl < 0.0f) {
      wl = 0.0f;
    }
    // Finalize s: it takes the "head" outcome with probability ws and the
    // alias l otherwise.
    uint32_t thresh = (uint32_t)((double)ws * kThreshScale);
    if (thresh > kFullThresh) {
      thresh = kFullThresh;
    }
    negTable_[s] = ((uint64_t)l << 32) | thresh;
    // The donor l keeps only its remaining weight above 1.
    if (wl < kOne) {
      negTable_[l] = ((uint64_t)smallHead << 32) | floatBits(wl);
      smallHead = l;
    } else {
      negTable_[l] = ((uint64_t)largeHead << 32) | floatBits(wl);
      largeHead = l;
    }
  }
  // Entries left over (at most one, due to rounding) sample themselves with
  // probability 1.
  for (uint32_t i = smallHead; i != kNone;) {
    const uint32_t next = (uint32_t)(negTable_[i] >> 32);
    negTable_[i] = ((uint64_t)i << 32) | kFullThresh;
    i = next;
  }
  for (uint32_t i = largeHead; i != kNone;) {
    const uint32_t next = (uint32_t)(negTable_[i] >> 32);
    negTable_[i] = ((uint64_t)i << 32) | kFullThresh;
    i = next;
  }
}

real NegativeSamplingLoss::forward(
    const std::vector<int32_t>& targets,
    int32_t targetIndex,
    Model::State& state,
    real lr,
    bool backprop) {
  assert(targetIndex >= 0);
  assert(targetIndex < targets.size());
  int32_t target = targets[targetIndex];
  real loss = binaryLogistic(target, state, true, lr, backprop);

  for (int32_t n = 0; n < neg_; n++) {
    auto negativeTarget = getNegative(target, state.rng);
    loss += binaryLogistic(negativeTarget, state, false, lr, backprop);
  }
  return loss;
}

int32_t NegativeSamplingLoss::getNegative(
    int32_t target,
    std::minstd_rand& rng) {
  const int32_t n = (int32_t)negTable_.size();
  // minstd_rand yields values in [1, 2^31 - 2]. Shift each draw to a zero-based
  // value in [0, 2^31 - 3]; one draw picks the column (multiply-shift, i.e.
  // floor(r * n / 2^31)), an independent draw is the threshold compared
  // against floor(p_i * 2^31). Two fixed RNG draws per attempt.
  int32_t negative;
  do {
    const uint64_t r0 = (uint64_t)((uint32_t)rng() - 1u);
    negative = (int32_t)((r0 * (uint64_t)n) >> 31);
    const uint64_t slot = negTable_[negative];
    const uint32_t r1 = (uint32_t)rng() - 1u;
    if (r1 >= (uint32_t)slot) {
      negative = (int32_t)(slot >> 32);
    }
  } while (negative == target);
  return negative;
}

HierarchicalSoftmaxLoss::HierarchicalSoftmaxLoss(
    std::shared_ptr<Matrix>& wo,
    const std::vector<int64_t>& targetCounts)
    : BinaryLogisticLoss(wo),
      paths_(),
      codes_(),
      tree_(),
      osz_(targetCounts.size()) {
  buildTree(targetCounts);
}

void HierarchicalSoftmaxLoss::buildTree(const std::vector<int64_t>& counts) {
  tree_.resize(2 * osz_ - 1);
  for (int32_t i = 0; i < 2 * osz_ - 1; i++) {
    tree_[i].parent = -1;
    tree_[i].left = -1;
    tree_[i].right = -1;
    tree_[i].count = 1e15;
    tree_[i].binary = false;
  }
  for (int32_t i = 0; i < osz_; i++) {
    tree_[i].count = counts[i];
  }
  int32_t leaf = osz_ - 1;
  int32_t node = osz_;
  for (int32_t i = osz_; i < 2 * osz_ - 1; i++) {
    int32_t mini[2] = {0};
    for (int32_t j = 0; j < 2; j++) {
      if (leaf >= 0 && tree_[leaf].count < tree_[node].count) {
        mini[j] = leaf--;
      } else {
        mini[j] = node++;
      }
    }
    tree_[i].left = mini[0];
    tree_[i].right = mini[1];
    tree_[i].count = tree_[mini[0]].count + tree_[mini[1]].count;
    tree_[mini[0]].parent = i;
    tree_[mini[1]].parent = i;
    tree_[mini[1]].binary = true;
  }
  for (int32_t i = 0; i < osz_; i++) {
    std::vector<int32_t> path;
    std::vector<bool> code;
    int32_t j = i;
    while (tree_[j].parent != -1) {
      path.push_back(tree_[j].parent - osz_);
      code.push_back(tree_[j].binary);
      j = tree_[j].parent;
    }
    paths_.push_back(path);
    codes_.push_back(code);
  }
}

real HierarchicalSoftmaxLoss::forward(
    const std::vector<int32_t>& targets,
    int32_t targetIndex,
    Model::State& state,
    real lr,
    bool backprop) {
  real loss = 0.0;
  int32_t target = targets[targetIndex];
  const std::vector<bool>& binaryCode = codes_[target];
  const std::vector<int32_t>& pathToRoot = paths_[target];
  for (int32_t i = 0; i < pathToRoot.size(); i++) {
    loss += binaryLogistic(pathToRoot[i], state, binaryCode[i], lr, backprop);
  }
  return loss;
}

void HierarchicalSoftmaxLoss::predict(
    int32_t k,
    real threshold,
    Predictions& heap,
    Model::State& state) const {
  dfs(k, threshold, 2 * osz_ - 2, 0.0, heap, state.hidden);
  std::sort_heap(heap.begin(), heap.end(), comparePairs);
}

void HierarchicalSoftmaxLoss::dfs(
    int32_t k,
    real threshold,
    int32_t node,
    real score,
    Predictions& heap,
    const Vector& hidden) const {
  if (score < std_log(threshold)) {
    return;
  }
  if (heap.size() == k && score < heap.front().first) {
    return;
  }

  if (tree_[node].left == -1 && tree_[node].right == -1) {
    heap.push_back(std::make_pair(score, node));
    std::push_heap(heap.begin(), heap.end(), comparePairs);
    if (heap.size() > k) {
      std::pop_heap(heap.begin(), heap.end(), comparePairs);
      heap.pop_back();
    }
    return;
  }

  real f = wo_->dotRow(hidden, node - osz_);
  f = 1. / (1 + std::exp(-f));

  dfs(k, threshold, tree_[node].left, score + std_log(1.0 - f), heap, hidden);
  dfs(k, threshold, tree_[node].right, score + std_log(f), heap, hidden);
}

SoftmaxLoss::SoftmaxLoss(std::shared_ptr<Matrix>& wo) : Loss(wo) {}

void SoftmaxLoss::computeOutput(Model::State& state) const {
  Vector& output = state.output;
  output.mul(*wo_, state.hidden);
  real max = output[0], z = 0.0;
  int32_t osz = output.size();
  for (int32_t i = 0; i < osz; i++) {
    max = std::max(output[i], max);
  }
  for (int32_t i = 0; i < osz; i++) {
    output[i] = exp(output[i] - max);
    z += output[i];
  }
  for (int32_t i = 0; i < osz; i++) {
    output[i] /= z;
  }
}

real SoftmaxLoss::forward(
    const std::vector<int32_t>& targets,
    int32_t targetIndex,
    Model::State& state,
    real lr,
    bool backprop) {
  computeOutput(state);

  assert(targetIndex >= 0);
  assert(targetIndex < targets.size());
  int32_t target = targets[targetIndex];

  if (backprop) {
    int32_t osz = wo_->size(0);
    for (int32_t i = 0; i < osz; i++) {
      real label = (i == target) ? 1.0 : 0.0;
      real alpha = lr * (label - state.output[i]);
      state.grad.addRow(*wo_, i, alpha);
      wo_->addVectorToRow(state.hidden, i, alpha);
    }
  }
  return -log(state.output[target]);
};

} // namespace fasttext
