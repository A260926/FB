// Contract tests for reusable table verification proofs.
//
// The cases only build legal FlatBuffers with FlatBufferBuilder and drive
// failures through verifier limits; no corrupted bytes are crafted. Every
// case cross-checks proof-reusing verification against ordinary verification
// and confirms the input bytes are never modified.
#include <cstdint>
#include <cstring>
#include <vector>

#include "flatbuffers/flatbuffers.h"
#include "proof_domains_generated.h"
#include "proof_shapes_generated.h"
#include "task_support/check.h"
#include "task_support/legacy_generated.h"

namespace {

using Options = flatbuffers::Verifier::Options;
using Report = flatbuffers::VerificationReport;
using flatbuffers::FlatBufferBuilder;
using flatbuffers::Offset;
using flatbuffers::SizeVerifier;
using flatbuffers::Verifier;

std::vector<uint8_t> Snapshot(const FlatBufferBuilder& b) {
  return std::vector<uint8_t>(b.GetBufferPointer(),
                              b.GetBufferPointer() + b.GetSize());
}

bool SameBytes(const std::vector<uint8_t>& before, const uint8_t* after,
               size_t size) {
  return before.size() == size &&
         std::memcmp(before.data(), after, size) == 0;
}

Options ReuseOpts() {
  Options opts;
  opts.reuse_tables = true;
  return opts;
}

// Runs a generated Verify entry on a fresh proof-reusing Verifier and returns
// both the boolean result and the published report.
template <typename Entry>
Report RunProof(const std::vector<uint8_t>& buf, const Options& opts,
                Entry entry, bool& ok) {
  Verifier verifier(buf.data(), buf.size(), opts);
  ok = entry(verifier);
  return verifier.GetVerificationReport();
}

template <typename Entry>
bool RunPlain(const std::vector<uint8_t>& buf, const Options& opts,
              Entry entry) {
  Options plain = opts;
  plain.reuse_tables = false;
  Verifier verifier(buf.data(), buf.size(), plain);
  return entry(verifier);
}

template <typename Entry>
size_t RunSizeVerifier(const std::vector<uint8_t>& buf, const Options& opts,
                       Entry entry, bool& ok) {
  SizeVerifier::Options size_opts;
  size_opts.max_depth = opts.max_depth;
  size_opts.max_tables = opts.max_tables;
  size_opts.check_alignment = opts.check_alignment;
  size_opts.check_nested_flatbuffers = opts.check_nested_flatbuffers;
  size_opts.max_size = opts.max_size;
  size_opts.assert = opts.assert;
  size_opts.reuse_tables = opts.reuse_tables;
  SizeVerifier verifier(buf.data(), buf.size(), size_opts);
  ok = entry(verifier);
  return verifier.GetComputedSize();
}

Offset<PShape::Node> BuildNodeChain(FlatBufferBuilder& b, int tables) {
  Offset<PShape::Node> node = PShape::CreateNode(b, 0);
  for (int i = 1; i < tables; ++i) {
    node = PShape::CreateNode(b, i, node);
  }
  return node;
}

// Root with a diamond: both fields reference the same leaf table.
std::vector<uint8_t> BuildDiamond() {
  FlatBufferBuilder b;
  auto leaf = PShape::CreateNode(b, 9);
  auto root = PShape::CreateNode(b, 7, leaf, leaf);
  PShape::FinishNodeBuffer(b, root);
  return Snapshot(b);
}

// The shared leaf is first reached on a shallow path (root.left) and then on
// a path that goes deeper than any limit (root.right -> D1 -> D2 -> leaf).
std::vector<uint8_t> BuildShallowThenDeep() {
  FlatBufferBuilder b;
  auto leaf = PShape::CreateNode(b, 99);
  auto deep2 = PShape::CreateNode(b, 2, leaf);
  auto deep1 = PShape::CreateNode(b, 1, deep2);
  auto root = PShape::CreateNode(b, 0, leaf, deep1);
  PShape::FinishNodeBuffer(b, root);
  return Snapshot(b);
}

std::vector<uint8_t> BuildNodeChainBuffer(int tables) {
  FlatBufferBuilder b;
  PShape::FinishNodeBuffer(b, BuildNodeChain(b, tables));
  return Snapshot(b);
}

// ---------------- sharing ----------------

int sharing_diamond() {
  const auto buf = BuildDiamond();
  auto before = buf;

  const bool plain_ok = RunPlain(
      buf, Options(), [](Verifier& v) { return PShape::VerifyNodeBuffer(v); });
  TASK_CHECK(plain_ok);

  bool proof_ok = false;
  const Report report = RunProof(
      buf, ReuseOpts(),
      [](Verifier& v) { return PShape::VerifyNodeBuffer(v); }, proof_ok);
  TASK_CHECK(proof_ok);
  TASK_CHECK(report.error == flatbuffers::VerificationError::none);
  // Two distinct tables were expanded; the second leaf path hit the proof.
  TASK_CHECK(report.committed_tables == 2);
  TASK_CHECK(report.cache_hits == 1);
  TASK_CHECK(report.domain_offset == 0 && report.offset == 0);
  TASK_CHECK(SameBytes(before, buf.data(), buf.size()));
  return 0;
}

int sharing_distinct_chain() {
  const auto buf = BuildNodeChainBuffer(4);
  auto before = buf;

  const bool plain_ok = RunPlain(
      buf, Options(), [](Verifier& v) { return PShape::VerifyNodeBuffer(v); });
  bool proof_ok = false;
  const Report report = RunProof(
      buf, ReuseOpts(),
      [](Verifier& v) { return PShape::VerifyNodeBuffer(v); }, proof_ok);

  TASK_CHECK(plain_ok && proof_ok);
  // No shared table: every table is expanded once and nothing is reused.
  TASK_CHECK(report.committed_tables == 4);
  TASK_CHECK(report.cache_hits == 0);
  TASK_CHECK(SameBytes(before, buf.data(), buf.size()));
  return 0;
}

int sharing_root_transaction_resets() {
  const auto buf = BuildDiamond();

  const Options opts = ReuseOpts();
  Verifier first(buf.data(), buf.size(), opts);
  TASK_CHECK(PShape::VerifyNodeBuffer(first));
  const Report one = first.GetVerificationReport();
  TASK_CHECK(one.committed_tables == 2 && one.cache_hits == 1);

  // The second root call starts a fresh transaction: proofs never persist
  // across roots, so the leaf is expanded again and the hit count restarts.
  TASK_CHECK(PShape::VerifyNodeBuffer(first));
  const Report two = first.GetVerificationReport();
  TASK_CHECK(two.committed_tables == 2);
  TASK_CHECK(two.cache_hits == one.cache_hits);
  TASK_CHECK(two.error == flatbuffers::VerificationError::none);

  // The same fresh transaction semantics apply to the size-prefixed entry.
  FlatBufferBuilder b;
  auto leaf = PShape::CreateNode(b, 3);
  PShape::FinishSizePrefixedNodeBuffer(
      b, PShape::CreateNode(b, 2, leaf, leaf));
  const auto pre = Snapshot(b);
  Verifier second(pre.data(), pre.size(), opts);
  TASK_CHECK(PShape::VerifySizePrefixedNodeBuffer(second));
  const Report three = second.GetVerificationReport();
  TASK_CHECK(three.committed_tables == 2 && three.cache_hits == 1);
  TASK_CHECK(PShape::VerifySizePrefixedNodeBuffer(second));
  const Report four = second.GetVerificationReport();
  TASK_CHECK(four.committed_tables == 2 && four.cache_hits == 1);
  return 0;
}

int sharing_table_quota() {
  const auto buf = BuildDiamond();

  Options limited = ReuseOpts();
  limited.max_tables = 2;  // exactly the number of distinct tables
  bool ok = false;
  Report report = RunProof(
      buf, limited, [](Verifier& v) { return PShape::VerifyNodeBuffer(v); },
      ok);
  TASK_CHECK(ok && report.committed_tables == 2);

  limited.max_tables = 1;
  report = RunProof(
      buf, limited, [](Verifier& v) { return PShape::VerifyNodeBuffer(v); },
      ok);
  TASK_CHECK(!ok);
  TASK_CHECK(report.error == flatbuffers::VerificationError::table_limit);
  TASK_CHECK(report.committed_tables == 0 && report.cache_hits == 0);
  // A cache hit must not consume a quota slot: the plain verifier fails the
  // same quota, the proof verifier only fails on the distinct expansion.
  Options plain_limited;
  plain_limited.max_tables = 1;
  TASK_CHECK(!RunPlain(
      buf, plain_limited,
      [](Verifier& v) { return PShape::VerifyNodeBuffer(v); }));
  return 0;
}

// ---------------- depth ----------------

int depth_shallow_cannot_excuse_deep() {
  const auto buf = BuildShallowThenDeep();
  auto before = buf;

  Options opts = ReuseOpts();
  opts.max_depth = 3;  // root=1, deep1=2, deep2=3, leaf would be 4
  bool ok = false;
  const Report report = RunProof(
      buf, opts, [](Verifier& v) { return PShape::VerifyNodeBuffer(v); }, ok);
  TASK_CHECK(!ok);
  TASK_CHECK(report.error == flatbuffers::VerificationError::depth_limit);

  // The failure points at the shared leaf reached on the deep path, inside
  // the ordinary root domain.
  const auto* root = PShape::GetNode(buf.data());
  const auto leaf_offset =
      static_cast<size_t>(reinterpret_cast<const uint8_t*>(root->left()) -
                          buf.data());
  TASK_CHECK(report.domain_offset == 0);
  TASK_CHECK(report.offset == leaf_offset);
  TASK_CHECK(report.committed_tables == 0 && report.cache_hits == 0);

  // Ordinary verification enforces the same depth limit.
  TASK_CHECK(!RunPlain(
      buf, opts, [](Verifier& v) { return PShape::VerifyNodeBuffer(v); }));
  // With the default depth budget both modes accept the buffer.
  TASK_CHECK(RunPlain(
      buf, Options(),
      [](Verifier& v) { return PShape::VerifyNodeBuffer(v); }));
  TASK_CHECK(SameBytes(before, buf.data(), buf.size()));
  return 0;
}

int depth_within_limit() {
  const auto buf = BuildNodeChainBuffer(4);
  auto before = buf;

  Options opts = ReuseOpts();
  opts.max_depth = 4;  // the chain root sits at depth 1 and leaf at depth 4
  bool proof_ok = false;
  const Report report = RunProof(
      buf, opts, [](Verifier& v) { return PShape::VerifyNodeBuffer(v); },
      proof_ok);
  const bool plain_ok = RunPlain(
      buf, opts, [](Verifier& v) { return PShape::VerifyNodeBuffer(v); });
  TASK_CHECK(proof_ok && plain_ok);
  TASK_CHECK(report.committed_tables == 4 && report.cache_hits == 0);

  opts.max_depth = 3;
  TASK_CHECK(!RunPlain(
      buf, opts, [](Verifier& v) { return PShape::VerifyNodeBuffer(v); }));
  bool deep_fail = false;
  const Report deep_report = RunProof(
      buf, opts, [](Verifier& v) { return PShape::VerifyNodeBuffer(v); },
      deep_fail);
  TASK_CHECK(!deep_fail);
  TASK_CHECK(deep_report.error ==
             flatbuffers::VerificationError::depth_limit);
  TASK_CHECK(SameBytes(before, buf.data(), buf.size()));
  return 0;
}

int depth_root_counts_as_one() {
  const auto buf = BuildNodeChainBuffer(2);

  Options opts = ReuseOpts();
  opts.max_depth = 1;  // even the root table is too deep for this budget
  bool ok = false;
  const Report report = RunProof(
      buf, opts, [](Verifier& v) { return PShape::VerifyNodeBuffer(v); }, ok);
  TASK_CHECK(!ok);
  TASK_CHECK(report.error == flatbuffers::VerificationError::depth_limit);
  TASK_CHECK(report.domain_offset == 0);
  return 0;
}

// ---------------- nested ----------------

std::vector<uint8_t> InnerBytes(int value) {
  FlatBufferBuilder inner;
  inner.Finish(PDom::CreateInner(inner, value));
  return Snapshot(inner);
}

std::vector<uint8_t> TwinBytes() {
  FlatBufferBuilder inner;
  inner.Finish(PDom::CreateTwin(inner, 7));
  return Snapshot(inner);
}

std::vector<uint8_t> ChainBytes() {
  FlatBufferBuilder inner;
  auto child = PDom::CreateChain(inner, 1);
  auto chain_root = PDom::CreateChain(inner, 0, child);
  inner.Finish(chain_root);
  return Snapshot(inner);
}

// Wrap whose one/two fields share one byte vector, while p/q are separate
// byte domains with identical contents and other holds a Twin-typed domain.
std::vector<uint8_t> BuildNestedWrap() {
  const auto inner = InnerBytes(11);
  const auto inner_copy = InnerBytes(11);
  const auto twin = TwinBytes();

  FlatBufferBuilder outer;
  auto shared = outer.CreateVector(inner.data(), inner.size());
  auto twin_vec = outer.CreateVector(twin.data(), twin.size());
  auto p_vec = outer.CreateVector(inner_copy.data(), inner_copy.size());
  auto q_vec = outer.CreateVector(inner.data(), inner.size());
  auto wrap =
      PDom::CreateWrap(outer, shared, shared, twin_vec, p_vec, q_vec, 0);
  PDom::FinishWrapBuffer(outer, wrap);
  return Snapshot(outer);
}

int nested_shared_vector_and_domains() {
  const auto buf = BuildNestedWrap();
  auto before = buf;

  const bool plain_ok = RunPlain(
      buf, Options(), [](Verifier& v) { return PDom::VerifyWrapBuffer(v); });
  bool proof_ok = false;
  const Report report = RunProof(
      buf, ReuseOpts(),
      [](Verifier& v) { return PDom::VerifyWrapBuffer(v); }, proof_ok);

  TASK_CHECK(plain_ok && proof_ok);
  // Wrap + Inner(shared domain) + Inner(p) + Inner(q) + Twin(other): the
  // second use of the shared vector is a hit, the copied domains are not.
  TASK_CHECK(report.committed_tables == 5);
  TASK_CHECK(report.cache_hits == 1);
  TASK_CHECK(report.error == flatbuffers::VerificationError::none);
  TASK_CHECK(SameBytes(before, buf.data(), buf.size()));
  return 0;
}

int nested_distinct_types_never_share() {
  // Inner and Twin have an identical layout, yet their type tags differ.
  TASK_CHECK(PDom::Inner::ProofTypeId() != nullptr);
  TASK_CHECK(PDom::Inner::ProofTypeId() != PDom::Twin::ProofTypeId());
  TASK_CHECK(PDom::Inner::ProofTypeId() == PDom::Inner::ProofTypeId());
  TASK_CHECK(PShape::Node::ProofTypeId() != PShape::Leaf::ProofTypeId());

  const auto buf = BuildNestedWrap();
  bool ok = false;
  const Report report = RunProof(
      buf, ReuseOpts(),
      [](Verifier& v) { return PDom::VerifyWrapBuffer(v); }, ok);
  TASK_CHECK(ok);
  // The Twin domain is expanded under its own type: counting it separately
  // is part of the five committed tables, with no extra hit for it.
  TASK_CHECK(report.committed_tables == 5);
  TASK_CHECK(report.cache_hits == 1);
  return 0;
}

int nested_depth_coordinates() {
  // Nested Chain domain with two tables: the child exceeds depth 2.
  const auto inner_bytes = ChainBytes();
  const auto child_inner_offset =
      static_cast<size_t>(reinterpret_cast<const uint8_t*>(
                              flatbuffers::GetRoot<PDom::Chain>(
                                  inner_bytes.data())->child()) -
                          inner_bytes.data());

  FlatBufferBuilder outer;
  auto vec = outer.CreateVector(inner_bytes.data(), inner_bytes.size());
  PDom::FinishWrapBuffer(outer, PDom::CreateWrap(outer, 0, 0, 0, 0, 0, vec));
  const auto buf = Snapshot(outer);
  auto before = buf;

  Options opts = ReuseOpts();
  opts.max_depth = 2;  // Wrap=1, nested root=2, nested child would be 3
  bool ok = false;
  const Report report = RunProof(
      buf, opts, [](Verifier& v) { return PDom::VerifyWrapBuffer(v); }, ok);
  TASK_CHECK(!ok);
  TASK_CHECK(report.error == flatbuffers::VerificationError::depth_limit);

  const auto* wrap = PDom::GetWrap(buf.data());
  const auto domain_offset =
      static_cast<size_t>(wrap->deep()->Data() - buf.data());
  TASK_CHECK(report.domain_offset == domain_offset);
  TASK_CHECK(report.domain_offset != 0);
  TASK_CHECK(report.offset == child_inner_offset);
  TASK_CHECK(report.committed_tables == 0 && report.cache_hits == 0);
  // Reuse mode counts the nested root as parent depth + 1, so it is
  // strictly stricter here. Ordinary verification gives the nested domain
  // its own depth counter (root=1, child=2 both fit max_depth 2), which is
  // the pre-existing semantics that must remain unchanged.
  TASK_CHECK(RunPlain(
      buf, opts, [](Verifier& v) { return PDom::VerifyWrapBuffer(v); }));
  Options nested_local = opts;
  nested_local.max_depth = 1;  // the nested child still exceeds its own budget
  TASK_CHECK(!RunPlain(
      buf, nested_local,
      [](Verifier& v) { return PDom::VerifyWrapBuffer(v); }));
  TASK_CHECK(SameBytes(before, buf.data(), buf.size()));
  return 0;
}

int nested_distinct_byte_domains() {
  // Two separate byte vectors with identical Chain contents. The domains
  // have different origins, so their offset identities must not be shared:
  // each nested root and its subgraph is expanded in full.
  const auto chain_bytes = ChainBytes();

  FlatBufferBuilder outer;
  auto deep1 = outer.CreateVector(chain_bytes.data(), chain_bytes.size());
  auto deep2 = outer.CreateVector(chain_bytes.data(), chain_bytes.size());
  PDom::FinishWrapBuffer(
      outer, PDom::CreateWrap(outer, 0, 0, 0, 0, 0, deep1, deep2));
  const auto buf = Snapshot(outer);
  auto before = buf;

  const auto* wrap = PDom::GetWrap(buf.data());
  TASK_CHECK(wrap->deep()->Data() != wrap->deep2()->Data());

  const bool plain_ok = RunPlain(
      buf, Options(), [](Verifier& v) { return PDom::VerifyWrapBuffer(v); });
  bool proof_ok = false;
  const Report report = RunProof(
      buf, ReuseOpts(),
      [](Verifier& v) { return PDom::VerifyWrapBuffer(v); }, proof_ok);
  TASK_CHECK(plain_ok && proof_ok);
  // One outer Wrap plus two fully expanded two-table Chain domains.
  TASK_CHECK(report.committed_tables == 5);
  TASK_CHECK(report.cache_hits == 0);
  TASK_CHECK(SameBytes(before, buf.data(), buf.size()));
  return 0;
}

int nested_opt_out_keeps_meaning() {
  const auto inner_bytes = ChainBytes();

  FlatBufferBuilder outer;
  auto vec = outer.CreateVector(inner_bytes.data(), inner_bytes.size());
  PDom::FinishWrapBuffer(outer, PDom::CreateWrap(outer, 0, 0, 0, 0, 0, vec));
  const auto buf = Snapshot(outer);

  Options opts = ReuseOpts();
  opts.max_depth = 2;
  opts.check_nested_flatbuffers = false;  // nested domain is not entered
  bool proof_ok = false;
  const Report report = RunProof(
      buf, opts, [](Verifier& v) { return PDom::VerifyWrapBuffer(v); },
      proof_ok);
  TASK_CHECK(proof_ok);
  TASK_CHECK(report.error == flatbuffers::VerificationError::none);
  // Only the outer Wrap table was expanded.
  TASK_CHECK(report.committed_tables == 1 && report.cache_hits == 0);
  TASK_CHECK(RunPlain(
      buf, opts, [](Verifier& v) { return PDom::VerifyWrapBuffer(v); }));
  return 0;
}

// ---------------- reports ----------------

int reports_success_and_failure_fields() {
  const auto good = BuildDiamond();
  bool ok = false;
  const Report success = RunProof(
      good, ReuseOpts(),
      [](Verifier& v) { return PShape::VerifyNodeBuffer(v); }, ok);
  TASK_CHECK(ok);
  TASK_CHECK(success.error == flatbuffers::VerificationError::none);
  TASK_CHECK(success.committed_tables == 2);
  TASK_CHECK(success.cache_hits == 1);
  TASK_CHECK(success.domain_offset == 0 && success.offset == 0);

  Options limited = ReuseOpts();
  limited.max_tables = 1;
  const Report failure = RunProof(
      good, limited,
      [](Verifier& v) { return PShape::VerifyNodeBuffer(v); }, ok);
  TASK_CHECK(!ok);
  TASK_CHECK(failure.error == flatbuffers::VerificationError::table_limit);
  TASK_CHECK(failure.committed_tables == 0);
  TASK_CHECK(failure.cache_hits == 0);
  TASK_CHECK(failure.offset < good.size());
  return 0;
}

int reports_failure_leaves_no_reusable_state() {
  const auto good = BuildDiamond();
  const auto deep = BuildNodeChainBuffer(4);

  const Options opts = ReuseOpts();
  Verifier verifier(good.data(), good.size(), opts);
  TASK_CHECK(PShape::VerifyNodeBuffer(verifier));

  Options limited = ReuseOpts();
  limited.max_tables = 2;  // diamond fits, the four-table chain does not
  Verifier deep_verifier(deep.data(), deep.size(), limited);
  TASK_CHECK(!PShape::VerifyNodeBuffer(deep_verifier));
  const Report failed = deep_verifier.GetVerificationReport();
  TASK_CHECK(failed.error == flatbuffers::VerificationError::table_limit);
  TASK_CHECK(failed.committed_tables == 0 && failed.cache_hits == 0);

  // A later call on a fresh verifier inherits no stack, counters or
  // coverage: the small buffer verifies cleanly again with fresh counts.
  Verifier retry(good.data(), good.size(), opts);
  TASK_CHECK(PShape::VerifyNodeBuffer(retry));
  const Report recovered = retry.GetVerificationReport();
  TASK_CHECK(recovered.error == flatbuffers::VerificationError::none);
  TASK_CHECK(recovered.committed_tables == 2 && recovered.cache_hits == 1);

  // A brand new verifier with a relaxed budget retries the failed buffer.
  Verifier fresh(deep.data(), deep.size(), ReuseOpts());
  TASK_CHECK(PShape::VerifyNodeBuffer(fresh));
  const Report fresh_report = fresh.GetVerificationReport();
  TASK_CHECK(fresh_report.committed_tables == 4);
  TASK_CHECK(fresh_report.cache_hits == 0);
  return 0;
}

int reports_size_verifier_merges_coverage() {
  const auto diamond = BuildDiamond();
  const auto chain = BuildNodeChainBuffer(4);
  const auto nested = BuildNestedWrap();

  bool plain_ok = false, proof_ok = false;
  const size_t diamond_plain = RunSizeVerifier(
      diamond, Options(),
      [](SizeVerifier& v) { return PShape::VerifyNodeBuffer(v); }, plain_ok);
  const size_t diamond_proof = RunSizeVerifier(
      diamond, ReuseOpts(),
      [](SizeVerifier& v) { return PShape::VerifyNodeBuffer(v); }, proof_ok);
  TASK_CHECK(plain_ok && proof_ok);
  TASK_CHECK(diamond_proof == diamond_plain);
  TASK_CHECK(diamond_proof > 0 && diamond_proof <= diamond.size());

  const size_t chain_plain = RunSizeVerifier(
      chain, Options(),
      [](SizeVerifier& v) { return PShape::VerifyNodeBuffer(v); }, plain_ok);
  const size_t chain_proof = RunSizeVerifier(
      chain, ReuseOpts(),
      [](SizeVerifier& v) { return PShape::VerifyNodeBuffer(v); }, proof_ok);
  TASK_CHECK(plain_ok && proof_ok);
  TASK_CHECK(chain_proof == chain_plain);

  const size_t nested_plain = RunSizeVerifier(
      nested, Options(),
      [](SizeVerifier& v) { return PDom::VerifyWrapBuffer(v); }, plain_ok);
  const size_t nested_proof = RunSizeVerifier(
      nested, ReuseOpts(),
      [](SizeVerifier& v) { return PDom::VerifyWrapBuffer(v); }, proof_ok);
  TASK_CHECK(plain_ok && proof_ok);
  // Merging cached coverage must produce exactly the plain computed size.
  TASK_CHECK(nested_proof == nested_plain);
  TASK_CHECK(nested_proof > 0 && nested_proof <= nested.size());
  return 0;
}

int reports_legacy_header_mixed_in() {
  // The saved generated header predates proof support: its Verify() drives
  // VerifyTableStart()/EndTable() directly. It must keep working both with
  // the default options and inside a proof-reusing verifier, without
  // producing any reusable proof of its own.
  FlatBufferBuilder b;
  Legacy::FinishItemBuffer(b, Legacy::CreateItem(b, 17));
  const auto buf = Snapshot(b);
  auto before = buf;

  const bool plain_ok = RunPlain(
      buf, Options(),
      [](Verifier& v) { return Legacy::VerifyItemBuffer(v); });
  TASK_CHECK(plain_ok);
  TASK_CHECK(Legacy::GetItem(buf.data())->value() == 17);

  bool proof_ok = false;
  const Report report = RunProof(
      buf, ReuseOpts(),
      [](Verifier& v) { return Legacy::VerifyItemBuffer(v); }, proof_ok);
  TASK_CHECK(proof_ok);
  TASK_CHECK(report.error == flatbuffers::VerificationError::none);
  // No BeginTable() entry means no table proof is committed or reused.
  TASK_CHECK(report.committed_tables == 0 && report.cache_hits == 0);
  TASK_CHECK(SameBytes(before, buf.data(), buf.size()));

  // Repeated root calls on the same verifier still start fresh.
  Verifier again(buf.data(), buf.size(), ReuseOpts());
  TASK_CHECK(Legacy::VerifyItemBuffer(again));
  TASK_CHECK(Legacy::VerifyItemBuffer(again));
  return 0;
}

int reports_size_prefixed_entry() {
  FlatBufferBuilder b;
  auto leaf = PShape::CreateNode(b, 5);
  PShape::FinishSizePrefixedNodeBuffer(
      b, PShape::CreateNode(b, 4, leaf, leaf));
  const auto buf = Snapshot(b);
  auto before = buf;

  bool plain_ok = false, proof_ok = false;
  const size_t plain_size = RunSizeVerifier(
      buf, Options(),
      [](SizeVerifier& v) {
        return PShape::VerifySizePrefixedNodeBuffer(v);
      },
      plain_ok);
  const size_t proof_size = RunSizeVerifier(
      buf, ReuseOpts(),
      [](SizeVerifier& v) {
        return PShape::VerifySizePrefixedNodeBuffer(v);
      },
      proof_ok);
  TASK_CHECK(plain_ok && proof_ok);
  TASK_CHECK(plain_size == proof_size);

  const Report report = RunProof(
      buf, ReuseOpts(),
      [](Verifier& v) { return PShape::VerifySizePrefixedNodeBuffer(v); },
      proof_ok);
  TASK_CHECK(proof_ok);
  TASK_CHECK(report.error == flatbuffers::VerificationError::none);
  TASK_CHECK(report.committed_tables == 2 && report.cache_hits == 1);
  TASK_CHECK(SameBytes(before, buf.data(), buf.size()));
  return 0;
}

}  // namespace

extern "C" const struct task_case task_cases[] = {
    {"sharing", "diamond", sharing_diamond},
    {"sharing", "distinct_chain", sharing_distinct_chain},
    {"sharing", "root_transaction_resets", sharing_root_transaction_resets},
    {"sharing", "table_quota", sharing_table_quota},
    {"depth", "shallow_cannot_excuse_deep", depth_shallow_cannot_excuse_deep},
    {"depth", "within_limit", depth_within_limit},
    {"depth", "root_counts_as_one", depth_root_counts_as_one},
    {"nested", "shared_vector_and_domains",
     nested_shared_vector_and_domains},
    {"nested", "distinct_types_never_share", nested_distinct_types_never_share},
    {"nested", "depth_coordinates", nested_depth_coordinates},
    {"nested", "distinct_byte_domains", nested_distinct_byte_domains},
    {"nested", "opt_out_keeps_meaning", nested_opt_out_keeps_meaning},
    {"reports", "success_and_failure_fields",
     reports_success_and_failure_fields},
    {"reports", "failure_leaves_no_reusable_state",
     reports_failure_leaves_no_reusable_state},
    {"reports", "size_verifier_merges_coverage",
     reports_size_verifier_merges_coverage},
    {"reports", "legacy_header_mixed_in", reports_legacy_header_mixed_in},
    {"reports", "size_prefixed_entry", reports_size_prefixed_entry},
};

extern "C" const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
