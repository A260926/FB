// Sample: reusable table verification proofs.
//
// VerifierTemplate::Options::reuse_tables lets a generated Verify() entry
// memoize the full verification proof of every table it expands. A proof is
// keyed by the byte domain (buffer start and length), the schema table type
// and the table offset, so a table reached through several paths (or a byte
// vector repeated in a nested_flatbuffer field) is fully expanded only once.
// Every root verification still runs in its own transaction: proofs never
// persist across root calls, the input buffer is never modified, and leaving
// reuse_tables at its default keeps the historical verification behavior and
// budgets byte-for-byte.
#include <cstdint>
#include <iostream>
#include <vector>

#include "flatbuffers/flatbuffers.h"
#include "proof_domains_generated.h"
#include "proof_shapes_generated.h"

namespace {

using flatbuffers::FlatBufferBuilder;
using flatbuffers::SizeVerifier;
using flatbuffers::Verifier;
using flatbuffers::VerificationError;

const char* ErrorName(VerificationError error) {
  switch (error) {
    case VerificationError::none: return "none";
    case VerificationError::depth_limit: return "depth_limit";
    case VerificationError::table_limit: return "table_limit";
    case VerificationError::invalid_buffer: return "invalid_buffer";
  }
  return "unknown";
}

void PrintReport(const char* label, bool ok,
                 const flatbuffers::VerificationReport& report) {
  std::cout << label << ": ok=" << (ok ? "true" : "false")
            << " error=" << ErrorName(report.error)
            << " committed_tables=" << report.committed_tables
            << " cache_hits=" << report.cache_hits
            << " domain_offset=" << report.domain_offset
            << " offset=" << report.offset << '\n';
}

std::vector<uint8_t> BuildSharedDiamond() {
  FlatBufferBuilder b;
  auto leaf = PShape::CreateNode(b, 9);
  PShape::FinishNodeBuffer(b, PShape::CreateNode(b, 7, leaf, leaf));
  return std::vector<uint8_t>(b.GetBufferPointer(),
                              b.GetBufferPointer() + b.GetSize());
}

std::vector<uint8_t> BuildNestedDomains() {
  FlatBufferBuilder inner;
  inner.Finish(PDom::CreateInner(inner, 11));
  const std::vector<uint8_t> inner_bytes(
      inner.GetBufferPointer(),
      inner.GetBufferPointer() + inner.GetSize());

  FlatBufferBuilder twin_builder;
  twin_builder.Finish(PDom::CreateTwin(twin_builder, 4));
  const std::vector<uint8_t> twin_bytes(
      twin_builder.GetBufferPointer(),
      twin_builder.GetBufferPointer() + twin_builder.GetSize());

  FlatBufferBuilder outer;
  // one and two reference the same byte vector, so the nested root proof is
  // completed once and reused on the second field.
  auto shared = outer.CreateVector(inner_bytes.data(), inner_bytes.size());
  auto other = outer.CreateVector(twin_bytes.data(), twin_bytes.size());
  PDom::FinishWrapBuffer(
      outer, PDom::CreateWrap(outer, shared, shared, other));
  return std::vector<uint8_t>(outer.GetBufferPointer(),
                              outer.GetBufferPointer() + outer.GetSize());
}

}  // namespace

int main() {
  // 1. A legal shared diamond: two distinct table expansions, one reuse.
  const auto diamond = BuildSharedDiamond();
  Verifier::Options reuse;
  reuse.reuse_tables = true;
  {
    Verifier verifier(diamond.data(), diamond.size(), reuse);
    const bool ok = PShape::VerifyNodeBuffer(verifier);
    PrintReport("shared diamond", ok, verifier.GetVerificationReport());
  }

  // 2. Legal nested domains: the nested verifier shares the root budget and
  //    transaction, while keeping its own domain boundary and identity.
  const auto nested = BuildNestedDomains();
  {
    Verifier verifier(nested.data(), nested.size(), reuse);
    const bool ok = PDom::VerifyWrapBuffer(verifier);
    PrintReport("nested domains", ok, verifier.GetVerificationReport());
  }

  // 3. A quota rejection: only distinct expansions occupy max_tables slots.
  Verifier::Options tight = reuse;
  tight.max_tables = 1;  // the diamond needs two distinct table expansions
  {
    Verifier verifier(diamond.data(), diamond.size(), tight);
    const bool ok = PShape::VerifyNodeBuffer(verifier);
    PrintReport("quota rejection", ok, verifier.GetVerificationReport());
  }

  // 4. Retry with a fresh Verifier after the failed call: no active stack,
  //    counters or coverage are inherited, and the same legal buffer passes.
  {
    Verifier verifier(diamond.data(), diamond.size(), reuse);
    const bool ok = PShape::VerifyNodeBuffer(verifier);
    PrintReport("fresh verifier retry", ok,
                verifier.GetVerificationReport());
  }

  // 5. SizeVerifier merges cached coverage and reports the same message size
  //    as a non-reusing verification.
  {
    SizeVerifier::Options plain_opts;
    SizeVerifier plain(diamond.data(), diamond.size(), plain_opts);
    const bool plain_ok = PShape::VerifyNodeBuffer(plain);

    SizeVerifier::Options proof_opts;
    proof_opts.reuse_tables = true;
    SizeVerifier proof(diamond.data(), diamond.size(), proof_opts);
    const bool proof_ok = PShape::VerifyNodeBuffer(proof);
    std::cout << "size verifier: plain_ok=" << plain_ok
              << " proof_ok=" << proof_ok
              << " plain_size=" << plain.GetComputedSize()
              << " proof_size=" << proof.GetComputedSize() << '\n';
  }

  std::cout << "PROOF_SAMPLE complete\n";
  return 0;
}
