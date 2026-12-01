/*
Tests for the optional linked-ID grammar mode.

Registers three groups through task_support/check.h:
  linked_edit   - closure-aware LinkedSplice semantics and isolation/retry
  linked_codec  - versioned sample format, binding, validation negatives,
                  strict grammar read rejection and legacy compatibility
  linked_mutator- real GrammarMutator::Mutate sweeps plus targeted proof that
                  Replace/Splice/Repeat edits propagate through ID closures

Every case returns 0 on success and uses TASK_CHECK for content assertions.
Grammar files are generated into the per-process temp directory so the tests
stay self-contained; no network or browser target is involved.
*/

#include "task_support/check.h"
#include "task_support/fixture.h"
#include "mutators/grammar/linked_ids.h"
#include "mutators/grammar/grammarmutator.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <unistd.h>

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

namespace {

// Deterministic xorshift PRNG with a caller-chosen seed (the bundled
// ScriptPRNG already provides scripted words; this gives seed variety).
class SeedPRNG : public PRNG {
public:
  explicit SeedPRNG(uint32_t seed) : state_(seed ? seed : 0x9e3779b9u) {}
  uint32_t Rand() override {
    uint32_t x = state_;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    state_ = x;
    return state_;
  }
private:
  uint32_t state_;
};

std::string WriteGrammarFile(const std::string& contents) {
  const char* tmp = std::getenv("TMPDIR");
  std::string dir = (tmp && *tmp) ? tmp : "/tmp";
  std::string tmpl = dir + "/jackalope_linked_test_XXXXXX";
  std::vector<char> buffer(tmpl.begin(), tmpl.end());
  buffer.push_back('\0');
  int fd = mkstemp(buffer.data());
  if (fd < 0) return std::string();
  FILE* file = fdopen(fd, "wb");
  if (!file) { close(fd); return std::string(); }
  size_t written = std::fwrite(contents.data(), 1, contents.size(), file);
  std::fclose(file);
  if (written != contents.size()) return std::string();
  return std::string(buffer.data());
}

void RemoveFile(const std::string& path) {
  if (!path.empty()) unlink(path.c_str());
}

// Loads a grammar from generated text. The temporary file is removed as soon
// as Grammar::Read has parsed it.
std::unique_ptr<Grammar> LoadGrammar(const std::string& contents, bool linked) {
  std::string path = WriteGrammarFile(contents);
  if (path.empty()) return nullptr;
  std::unique_ptr<Grammar> grammar(new Grammar());
  grammar->SetLinkedIDs(linked);
  if (!grammar->Read(path.c_str())) {
    RemoveFile(path);
    return nullptr;
  }
  RemoveFile(path);
  return grammar;
}

Sample GenerateSample(Grammar& grammar, const char* root, PRNG* prng) {
  Grammar::TreeNode* tree = grammar.GenerateTree(root, prng);
  if (!tree) throw std::runtime_error("GenerateTree returned null");
  Sample sample;
  grammar.EncodeSample(tree, &sample);
  delete tree;
  return sample;
}

std::unique_ptr<Grammar::TreeNode> DecodeTree(Grammar& grammar, Sample& sample) {
  return std::unique_ptr<Grammar::TreeNode>(grammar.DecodeSample(&sample));
}

Grammar::TreeNode* NodeAt(Grammar::TreeNode* root,
                          const std::vector<size_t>& path) {
  Grammar::TreeNode* current = root;
  for (size_t index : path) {
    if (!current || index >= current->children.size()) return nullptr;
    current = current->children[index];
  }
  return current;
}

std::string SubtreeText(Grammar& grammar, Grammar::TreeNode* node) {
  std::string out;
  grammar.ToString(node, out);
  return out;
}

std::string SampleBytes(const Sample& sample) {
  return std::string(sample.bytes, sample.size);
}

uint64_t ReadLeU64(const unsigned char* p) {
  uint64_t value = 0;
  for (int i = 0; i < 8; ++i)
    value |= static_cast<uint64_t>(p[i]) << (8 * i);
  return value;
}

// Returns true when the paired trees differ in a node-local witness/byte at
// depth >= min_depth (root is depth 0). Index-wise walk; variable-length
// repeat child lists count as a deep difference at the repeat node depth.
bool HasDeepOwnDifference(const Grammar::TreeNode* a,
                          const Grammar::TreeNode* b,
                          int depth) {
  if (!a || !b) return depth >= 1;
  if (a->type != b->type) return depth >= 1;
  if (a->type == Grammar::STRINGTYPE) {
    if (!a->string || !b->string || *a->string != *b->string)
      return depth >= 1;
    return false;
  }
  if (a->symbol != b->symbol || a->production != b->production)
    return depth >= 1;
  size_t common = std::min(a->children.size(), b->children.size());
  for (size_t i = 0; i < common; ++i) {
    if (HasDeepOwnDifference(a->children[i], b->children[i], depth + 1))
      return true;
  }
  if (a->children.size() != b->children.size()) return depth >= 1;
  return false;
}

// A malformed/foreign sample must fail both DecodeSample (null tree) and
// ValidateLinkedSample (false + nonempty diagnostic).
bool RejectSample(Grammar& grammar, const Sample& bad) {
  std::string error;
  Grammar::TreeNode* tree =
      grammar.DecodeSample(const_cast<Sample*>(&bad));
  if (tree) {
    delete tree;
    return false;
  }
  if (ValidateLinkedSample(grammar, bad, &error)) return false;
  return !error.empty();
}

// Grammar texts used by the cases.

// Same shape as the shipped fixtures/linked.grammar: rule 0 links the two
// <tag> copies with id=1, rule 1 has no id relationship.
const char* const G_LINK =
  "<root> = <tag id=1>|<tag id=1>\n"
  "<root> = <tag>|<tag>\n"
  "<tag> = a\n"
  "<tag> = b\n";

// Nested closure: root rule links two <wrap> instances (id=1 at root scope);
// each wrap rule links two <inner> instances (same numeric id 1, but a
// different rule-instance scope). Literal anchors make unaffected siblings
// observable.
const char* const G_NESTED =
  "<root> = R<wrap id=1>Z<wrap id=1>Q\n"
  "<wrap> = <inner id=1>|<inner id=1>\n"
  "<inner> = A\n"
  "<inner> = B\n";

// Two independent <box> rule instances live as repeat children of one root;
// each box has its own id=1 <tok> pair. Equal numeric ids across the sibling
// box instances must not bind.
const char* const G_SCOPE =
  "<root> = <repeat_box>\n"
  "<box> = <tok id=1>|<tok id=1>\n"
  "<tok> = a\n"
  "<tok> = b\n";

// Ambiguous pair of root productions with the same shape but different ID
// relationships: rule 0 links the pair copies (id=1); rule 1 has no ids.
const char* const G_AMBIG =
  "<root> = <pair id=1>|<pair id=1>\n"
  "<root> = <pair>|<pair>\n"
  "<pair> = x\n"
  "<pair> = y\n";

// Rich mutator grammar: outer linked tags with literal anchors, a nested
// linked group inside <box> (id=2) and an ungrouped repeat node.
const char* const G_MUT =
  "<root> = P0<tag id=1>P1<tag id=1>P2<box>P3<repeat_item>P4\n"
  "<box> = <tag id=2>Q<tag id=2>\n"
  "<item> = i\n"
  "<item> = j\n"
  "<tag> = a\n"
  "<tag> = b\n";

// Outer linked pair of repeat nodes: editing one repeat child list must
// mirror to the other outer copy.
const char* const G_MREP =
  "<root> = <repeat_item id=1>|<repeat_item id=1>\n"
  "<item> = a\n"
  "<item> = b\n";

// A grammar with a deliberately different binding for wrong-binding tests.
const char* const G_OTHER =
  "<root> = <other id=1>\n"
  "<other> = q\n";

// Same numeric id attached to different symbols inside one rule: linked
// mode must refuse this at Read time.
const char* const G_CONFLICT =
  "<root> = <alpha id=1>|<beta id=1>\n"
  "<alpha> = a\n"
  "<beta> = b\n";

// GrammarMutator exposing the protected operations/candidates to the tests.
class LinkedProbe : public GrammarMutator {
public:
  explicit LinkedProbe(Grammar* grammar, double falloff = 1.0)
      : GrammarMutator(grammar, falloff) {}

  void ClearInteresting() { interesting_trees.clear(); }
  void AddInteresting(Grammar::TreeNode* tree) { interesting_trees.push_back(tree); }

  void FillCandidates(Grammar::TreeNode* root) {
    candidates.clear();
    GetMutationCandidates(candidates, root, nullptr, 0, MAX_DEPTH, 1.0);
  }
  void FillRepeatCandidates(Grammar::TreeNode* root) {
    repeat_candidates.clear();
    GetMutationCandidates(repeat_candidates, root, nullptr, 0, MAX_DEPTH, 1.0,
                          true);
  }
  void PushSingleCandidate(Grammar::TreeNode* node, int depth,
                           std::vector<size_t> path) {
    candidates.clear();
    candidates.push_back(MutationCandidate{node, depth, 1.0, std::move(path)});
  }
  int RunReplace(Grammar::TreeNode* root, PRNG* prng) {
    return ReplaceNode(root, prng);
  }
  int RunSplice(Grammar::TreeNode* root, PRNG* prng) {
    return Splice(root, prng);
  }
  int RunRepeatMutator(Grammar::TreeNode* root, PRNG* prng) {
    return RepeatMutator(root, prng);
  }
  int RunRepeatSplice(Grammar::TreeNode* root, PRNG* prng) {
    return RepeatSplice(root, prng);
  }
};

// Finds a deterministic seed whose generated repeat node has at least
// min_children children.
Sample FindRepeatSample(Grammar& grammar, const char* root_symbol,
                        size_t repeat_path_child, size_t min_children,
                        uint32_t* used_seed) {
  for (uint32_t seed = 1; seed < 500; ++seed) {
    SeedPRNG rng(seed);
    Sample sample = GenerateSample(grammar, root_symbol, &rng);
    std::unique_ptr<Grammar::TreeNode> tree = DecodeTree(grammar, sample);
    Grammar::TreeNode* repeat_node =
        NodeAt(tree.get(), std::vector<size_t>{repeat_path_child});
    if (repeat_node && repeat_node->type == Grammar::SYMBOLTYPE &&
        repeat_node->symbol->repeat &&
        repeat_node->children.size() >= min_children) {
      if (used_seed) *used_seed = seed;
      return sample;
    }
  }
  throw std::runtime_error("no repeat sample with enough children found");
}

}  // namespace

// ---------------------------------------------------------------------------
// linked_edit group
// ---------------------------------------------------------------------------

static int CaseEditSecondCopyRetryIsolation(void) {
  std::unique_ptr<Grammar> grammar = LoadGrammar(G_LINK, true);
  TASK_CHECK(grammar);

  Sample base = make_sample(*grammar, {0, 0});   // a|a via linked rule 0
  Sample donor = make_sample(*grammar, {0, 1}); // b|b via linked rule 0
  TASK_CHECK(text(*grammar, base) == "a|a");
  TASK_CHECK(text(*grammar, donor) == "b|b");

  const std::string donor_before = SampleBytes(donor);
  const std::string base_snapshot = SampleBytes(base);
  std::string error;

  // Bad path: false + diagnostic, destination byte-for-byte unchanged.
  TASK_CHECK(!LinkedSplice(*grammar, &base, {99}, donor, {0}, &error));
  TASK_CHECK(!error.empty());
  TASK_CHECK(SampleBytes(base) == base_snapshot);
  TASK_CHECK(SampleBytes(donor) == donor_before);

  // Retry with the valid path selecting the SECOND linked tag (child index 2);
  // the closure must also rewrite the first tag (child index 0).
  error.clear();
  TASK_CHECK(LinkedSplice(*grammar, &base, {2}, donor, {0}, &error));
  TASK_CHECK(error.empty());
  TASK_CHECK(text(*grammar, base) == "b|b");
  TASK_CHECK(ValidateLinkedSample(*grammar, base, &error));
  TASK_CHECK(error.empty());  // validation succeeds without a diagnostic

  // Donor (stored context) stays untouched and independently owned.
  TASK_CHECK(SampleBytes(donor) == donor_before);

  auto after = DecodeTree(*grammar, base);
  TASK_CHECK(after->production == 0);
  TASK_CHECK(after->children[0]->production == 1);
  TASK_CHECK(after->children[2]->production == 1);
  TASK_CHECK(LinkedSubtreesEqual(after->children[0], after->children[2]));

  // Flip-flop: edit the FIRST copy with an a donor; the selected edit is the
  // authority and propagation brings the second copy back to a as well.
  Sample donor_a = make_sample(*grammar, {0, 0});
  TASK_CHECK(LinkedSplice(*grammar, &base, {0}, donor_a, {0}, &error));
  TASK_CHECK(text(*grammar, base) == "a|a");
  auto flipped = DecodeTree(*grammar, base);
  TASK_CHECK(flipped->children[0]->production == 0);
  TASK_CHECK(flipped->children[2]->production == 0);
  TASK_CHECK(LinkedSubtreesEqual(flipped->children[0], flipped->children[2]));

  // A donor path selecting a STRINGTYPE node (donor b|b, path {0,0} is the
  // "b" terminal inside the first tag) must be rejected as a type mismatch
  // and leave the destination byte-for-byte unchanged.
  const std::string snap3 = SampleBytes(base);
  TASK_CHECK(!LinkedSplice(*grammar, &base, {2}, donor, {0, 0}, &error));
  TASK_CHECK(!error.empty());
  TASK_CHECK(SampleBytes(base) == snap3);
  return 0;
}

static int CaseNestedClosureTransitive(void) {
  std::unique_ptr<Grammar> grammar = LoadGrammar(G_NESTED, true);
  TASK_CHECK(grammar);
  std::string error;

  // Scripted generation: every rule chooses index 0 and terminals are A.
  Sample base = make_sample(*grammar, {0, 0, 0});
  TASK_CHECK(text(*grammar, base) == "RA|AZA|AQ");

  ScriptPRNG inner_b_rng({1});
  Sample donor_b = GenerateSample(*grammar, "inner", &inner_b_rng);
  TASK_CHECK(text(*grammar, donor_b) == "B");

  // Edit the LAST copy: root path {3} is the second <wrap>; {3,2} is its
  // second <inner>. Transitive closure over outer id=1 x inner id=1 reaches
  // all four inner nodes: {1,0},{1,2},{3,0},{3,2}.
  TASK_CHECK(LinkedSplice(*grammar, &base, {3, 2}, donor_b, {}, &error));
  TASK_CHECK(error.empty());
  TASK_CHECK(text(*grammar, base) == "RB|BZB|BQ");
  TASK_CHECK(ValidateLinkedSample(*grammar, base, &error));

  auto tree = DecodeTree(*grammar, base);
  const std::vector<std::vector<size_t> > closure = {
      {1, 0}, {1, 2}, {3, 0}, {3, 2}};
  Grammar::TreeNode* first = nullptr;
  for (const auto& path : closure) {
    Grammar::TreeNode* node = NodeAt(tree.get(), path);
    TASK_CHECK(node != nullptr);
    TASK_CHECK(node->type == Grammar::SYMBOLTYPE);
    TASK_CHECK(node->symbol->name == "inner");
    TASK_CHECK(node->production == 1);  // rule <inner> = B
    TASK_CHECK(node->children.size() == 1);
    TASK_CHECK(node->children[0]->type == Grammar::STRINGTYPE);
    TASK_CHECK(*node->children[0]->string == "B");
    if (!first) first = node;
    TASK_CHECK(LinkedSubtreesEqual(first, node));
  }
  // Unaffected anchors and separators retain their original bytes.
  TASK_CHECK(*NodeAt(tree.get(), {0})->string == "R");
  TASK_CHECK(*NodeAt(tree.get(), {2})->string == "Z");
  TASK_CHECK(*NodeAt(tree.get(), {4})->string == "Q");
  TASK_CHECK(*NodeAt(tree.get(), {1, 1})->string == "|");
  TASK_CHECK(*NodeAt(tree.get(), {3, 1})->string == "|");

  // Selecting the FIRST inner of the FIRST wrap reaches the same closure.
  Sample base2 = make_sample(*grammar, {0, 0, 0});
  TASK_CHECK(LinkedSplice(*grammar, &base2, {1, 0}, donor_b, {}, &error));
  TASK_CHECK(text(*grammar, base2) == "RB|BZB|BQ");
  TASK_CHECK(ValidateLinkedSample(*grammar, base2, &error));
  return 0;
}

static int CaseSameNumericIdIndependentScopes(void) {
  std::unique_ptr<Grammar> grammar = LoadGrammar(G_SCOPE, true);
  TASK_CHECK(grammar);

  uint32_t seed = 0;
  // root child 0 is the <repeat_box> node; it must have >= 2 box children.
  Sample base = FindRepeatSample(*grammar, "root", 0, 2, &seed);
  auto before = DecodeTree(*grammar, base);
  Grammar::TreeNode* repeat_node = NodeAt(before.get(), {0});
  TASK_CHECK(repeat_node != nullptr);
  TASK_CHECK(repeat_node->symbol->repeat);
  TASK_CHECK(repeat_node->children.size() >= 2);
  Grammar::TreeNode* box0 = repeat_node->children[0];
  TASK_CHECK(box0);
  const std::string box0_before = SubtreeText(*grammar, box0);
  TASK_CHECK(box0_before.size() == 3 && box0_before[1] == '|');

  ScriptPRNG tok_b_rng({1});
  Sample donor_tok_b = GenerateSample(*grammar, "tok", &tok_b_rng);
  TASK_CHECK(text(*grammar, donor_tok_b) == "b");

  std::string error;
  // Edit the second tok of the SECOND box instance: path {0,1,2}. The
  // closure only remaps inside box1's own id=1 group ({0,2}); the sibling
  // box0 instance shares the numeric id 1 but is a different rule instance.
  TASK_CHECK(LinkedSplice(*grammar, &base, {0, 1, 2}, donor_tok_b, {}, &error));
  TASK_CHECK(error.empty());
  TASK_CHECK(ValidateLinkedSample(*grammar, base, &error));

  auto after = DecodeTree(*grammar, base);
  Grammar::TreeNode* after_repeat = NodeAt(after.get(), {0});
  Grammar::TreeNode* after_box0 = after_repeat->children[0];
  Grammar::TreeNode* after_box1 = after_repeat->children[1];
  TASK_CHECK(SubtreeText(*grammar, after_box1) == "b|b");
  TASK_CHECK(LinkedSubtreesEqual(after_box1->children[0], after_box1->children[2]));
  // The sibling box instance (same numeric id 1, different rule instance) is
  // untouched at the witness/structure/bytes level.
  Grammar::TreeNode* before_box0 = NodeAt(before.get(), {0, 0});
  TASK_CHECK(LinkedSubtreesEqual(after_box0, before_box0));
  TASK_CHECK(SubtreeText(*grammar, after_box0) == box0_before);
  return 0;
}

static int CaseCrossSampleUnlinkedScopeIsolation(void) {
  std::unique_ptr<Grammar> grammar = LoadGrammar(G_AMBIG, true);
  TASK_CHECK(grammar);
  std::string error;

  // Rule 1 has the same shape but no id relationship: words force root
  // rule 1 and both pair choices to y.
  Sample unlinked = make_sample(*grammar, {1, 1, 1});
  TASK_CHECK(text(*grammar, unlinked) == "y|y");
  Sample donor_x = make_sample(*grammar, {0, 0}); // linked rule 0 -> x|x
  TASK_CHECK(text(*grammar, donor_x) == "x|x");
  const std::string donor_snapshot = SampleBytes(donor_x);

  // Splice the FIRST pair of the unlinked rule instance with donor's first
  // pair. No group exists in root rule 1, so the second pair stays y.
  TASK_CHECK(LinkedSplice(*grammar, &unlinked, {0}, donor_x, {0}, &error));
  TASK_CHECK(error.empty());
  TASK_CHECK(text(*grammar, unlinked) == "x|y");
  TASK_CHECK(ValidateLinkedSample(*grammar, unlinked, &error));
  TASK_CHECK(SampleBytes(donor_x) == donor_snapshot);

  // The linked rule-0 sample still propagates across its own id group.
  Sample linked = make_sample(*grammar, {0, 0});
  Sample donor_y = make_sample(*grammar, {0, 1}); // y|y
  TASK_CHECK(LinkedSplice(*grammar, &linked, {2}, donor_y, {0}, &error));
  TASK_CHECK(text(*grammar, linked) == "y|y");
  TASK_CHECK(ValidateLinkedSample(*grammar, linked, &error));
  return 0;
}

// ---------------------------------------------------------------------------
// linked_codec group
// ---------------------------------------------------------------------------

static int CaseCodecRoundtripWitnesses(void) {
  std::unique_ptr<Grammar> grammar = LoadGrammar(G_LINK, true);
  TASK_CHECK(grammar);

  Sample sample_a = make_sample(*grammar, {0, 0});
  Sample sample_b = make_sample(*grammar, {0, 1});
  std::string error;
  TASK_CHECK(ValidateLinkedSample(*grammar, sample_a, &error));
  TASK_CHECK(ValidateLinkedSample(*grammar, sample_b, &error));

  auto tree_a = DecodeTree(*grammar, sample_a);
  TASK_CHECK(tree_a);
  TASK_CHECK(tree_a->type == Grammar::SYMBOLTYPE);
  TASK_CHECK(tree_a->symbol->name == "root");
  TASK_CHECK(tree_a->production == 0);
  TASK_CHECK(tree_a->children.size() == 3);
  TASK_CHECK(tree_a->children[0]->production == 0);  // tag rule 0 = a
  TASK_CHECK(tree_a->children[2]->production == 0); // id copy witness

  auto tree_b = DecodeTree(*grammar, sample_b);
  TASK_CHECK(tree_b->children[0]->production == 1);  // tag rule 1 = b
  TASK_CHECK(tree_b->children[2]->production == 1);

  // Re-encoding a decoded witness tree must reproduce the exact bytes.
  Sample re_a;
  grammar->EncodeSample(tree_a.get(), &re_a);
  TASK_CHECK(re_a.size == sample_a.size);
  TASK_CHECK(std::memcmp(re_a.bytes, sample_a.bytes, sample_a.size) == 0);
  Sample re_b;
  grammar->EncodeSample(tree_b.get(), &re_b);
  TASK_CHECK(re_b.size == sample_b.size);
  TASK_CHECK(std::memcmp(re_b.bytes, sample_b.bytes, sample_b.size) == 0);

  // The delivery prefix still carries the plain target text.
  uint64_t prefix_len = ReadLeU64(reinterpret_cast<const unsigned char*>(sample_a.bytes));
  TASK_CHECK(prefix_len == 3);
  TASK_CHECK(std::string(sample_a.bytes + 8, static_cast<size_t>(prefix_len)) == "a|a");
  return 0;
}

static int CaseCodecLegacySeparation(void) {
  std::string path = WriteGrammarFile(G_LINK);
  TASK_CHECK(!path.empty());

  Grammar loose;
  loose.SetLinkedIDs(false);  // default loose mode
  TASK_CHECK(loose.Read(path.c_str()));
  Sample legacy = make_sample(loose, {0, 0});
  TASK_CHECK(text(loose, legacy) == "a|a");
  auto legacy_tree = loose.DecodeSample(&legacy);
  TASK_CHECK(legacy_tree != nullptr);
  delete legacy_tree;

  Grammar linked;
  linked.SetLinkedIDs(true);
  TASK_CHECK(linked.Read(path.c_str()));
  RemoveFile(path);

  // Linked mode rejects legacy samples that lack the versioned witness record.
  std::string error;
  TASK_CHECK(linked.DecodeSample(&legacy) == nullptr);
  TASK_CHECK(!ValidateLinkedSample(linked, legacy, &error));
  TASK_CHECK(!error.empty());

  // Linked samples still round-trip through the linked decoder.
  Sample linked_sample = make_sample(linked, {0, 0});
  TASK_CHECK(text(linked, linked_sample) == "a|a");
  TASK_CHECK(ValidateLinkedSample(linked, linked_sample, &error));
  return 0;
}

static int CaseCodecMalformedInputs(void) {
  std::unique_ptr<Grammar> grammar = LoadGrammar(G_LINK, true);
  TASK_CHECK(grammar);
  Sample valid = make_sample(*grammar, {0, 0});

  // Truncation at several boundaries.
  const size_t cuts[] = {0, 1, 7, 8, 9, 11,
                         valid.size > 20 ? valid.size - 1 : 10};
  for (size_t cut : cuts) {
    if (cut > valid.size) continue;
    Sample truncated;
    truncated.Init(valid.bytes, cut);
    TASK_CHECK(RejectSample(*grammar, truncated));
  }

  // Claimed prefix length beyond the sample.
  Sample prefix_lie;
  prefix_lie.Init(valid.bytes, valid.size);
  uint64_t huge = UINT64_MAX;
  std::memcpy(prefix_lie.bytes, &huge, sizeof(huge));
  TASK_CHECK(RejectSample(*grammar, prefix_lie));

  // Trailing data.
  Sample trailing;
  trailing.Init(valid.bytes, valid.size);
  trailing.Append(const_cast<char*>("Z"), 1);
  TASK_CHECK(RejectSample(*grammar, trailing));

  // Oversize sample (> 1 MiB).
  Sample oversize;
  oversize.Init(LINKED_MAX_SAMPLE_BYTES + 1);
  TASK_CHECK(RejectSample(*grammar, oversize));

  // Bad magic.
  Sample bad_magic;
  bad_magic.Init(valid.bytes, valid.size);
  size_t text_len = static_cast<size_t>(ReadLeU64(
      reinterpret_cast<const unsigned char*>(valid.bytes)));
  std::memset(bad_magic.bytes + 8 + text_len, 'X', 4);
  TASK_CHECK(RejectSample(*grammar, bad_magic));

  // Unsupported version (version u32 sits right after the 4-byte magic).
  Sample bad_version;
  bad_version.Init(valid.bytes, valid.size);
  size_t version_offset = 8 + text_len + 4;
  uint32_t version = 2;
  std::memcpy(bad_version.bytes + version_offset, &version, sizeof(version));
  TASK_CHECK(RejectSample(*grammar, bad_version));

  // Empty sample.
  Sample empty;
  TASK_CHECK(RejectSample(*grammar, empty));
  return 0;
}

static int CaseCodecWrongGrammarBinding(void) {
  std::unique_ptr<Grammar> grammar_link = LoadGrammar(G_LINK, true);
  std::unique_ptr<Grammar> grammar_other = LoadGrammar(G_OTHER, true);
  TASK_CHECK(grammar_link && grammar_other);

  Sample linked_sample = make_sample(*grammar_link, {0, 0});
  std::string error;
  TASK_CHECK(ValidateLinkedSample(*grammar_link, linked_sample, &error));

  TASK_CHECK(grammar_other->DecodeSample(&linked_sample) == nullptr);
  TASK_CHECK(!ValidateLinkedSample(*grammar_other, linked_sample, &error));
  TASK_CHECK(!error.empty());
  TASK_CHECK(error.find("binding") != std::string::npos);

  // A sample produced by the other grammar is likewise rejected by the link
  // grammar (and its own validation passes).
  SeedPRNG other_rng(3);
  Sample other_sample = GenerateSample(*grammar_other, "root", &other_rng);
  TASK_CHECK(ValidateLinkedSample(*grammar_other, other_sample, &error));
  TASK_CHECK(!ValidateLinkedSample(*grammar_link, other_sample, &error));
  return 0;
}

static int CaseCodecGroupAndTextMismatch(void) {
  std::unique_ptr<Grammar> grammar = LoadGrammar(G_AMBIG, true);
  TASK_CHECK(grammar);
  std::string error;

  // Group mismatch: build the rule-1 sample x|y (independent pair choices),
  // then rewrite the root witness to rule 0 (the linked id=1 production) and
  // re-encode with a consistent x|y prefix. Shape checks pass, but the two
  // id peers have different production choices/bytes.
  Sample divergent = make_sample(*grammar, {1, 0, 1}); // root rule1: x then y
  TASK_CHECK(text(*grammar, divergent) == "x|y");
  {
    auto tree = DecodeTree(*grammar, divergent);
    TASK_CHECK(tree->production == 1);
    tree->production = 0;  // claim the linked rule 0
    Sample tampered;
    grammar->EncodeSample(tree.get(), &tampered);
    TASK_CHECK(grammar->DecodeSample(&tampered) == nullptr);
    TASK_CHECK(!ValidateLinkedSample(*grammar, tampered, &error));
    TASK_CHECK(!error.empty());
    TASK_CHECK(error.find("group") != std::string::npos);
  }

  // Text/tree mismatch: flip the first delivery-prefix byte of a valid x|x
  // linked sample; the tree still renders x|x.
  Sample valid = make_sample(*grammar, {0, 0});
  Sample text_tamper;
  text_tamper.Init(valid.bytes, valid.size);
  TASK_CHECK(text_tamper.size >= 9);
  text_tamper.bytes[8] = 'y';  // first byte of the delivered "x|x"
  TASK_CHECK(grammar->DecodeSample(&text_tamper) == nullptr);
  TASK_CHECK(!ValidateLinkedSample(*grammar, text_tamper, &error));
  TASK_CHECK(error.find("text") != std::string::npos);
  return 0;
}

static int CaseCodecConflictingIDsRejectedAtRead(void) {
  std::string path = WriteGrammarFile(G_CONFLICT);
  TASK_CHECK(!path.empty());

  Grammar strict;
  strict.SetLinkedIDs(true);
  int linked_rc = strict.Read(path.c_str());
  TASK_CHECK(linked_rc == 0);  // explicit rejection

  Grammar loose;
  loose.SetLinkedIDs(false);
  TASK_CHECK(loose.Read(path.c_str()) == 1);  // loose mode keeps old behavior
  RemoveFile(path);

  // Same numeric id reused in DIFFERENT rules (root scope and wrap scope) is
  // legal and must load in linked mode.
  std::unique_ptr<Grammar> nested = LoadGrammar(G_NESTED, true);
  TASK_CHECK(nested);
  return 0;
}

// ---------------------------------------------------------------------------
// linked_mutator group
// ---------------------------------------------------------------------------

static int CaseMutatorRandomSweep(void) {
  std::unique_ptr<Grammar> grammar = LoadGrammar(G_MUT, true);
  TASK_CHECK(grammar);

  SeedPRNG base_rng(777);
  Sample base = GenerateSample(*grammar, "root", &base_rng);
  const std::string base_text = text(*grammar, base);
  auto base_tree = DecodeTree(*grammar, base);
  TASK_CHECK(base_tree);

  LinkedProbe mutator(grammar.get(), 1.1);
  mutator.ClearInteresting();
  std::unique_ptr<MutatorSampleContext> base_ctx(
      mutator.CreateSampleContext(&base));
  mutator.InitRound(&base, base_ctx.get());

  // A couple of same-grammar donor trees enlarge the Splice donor pool.
  SeedPRNG donor_rng1(11), donor_rng2(22);
  Sample donor1 = GenerateSample(*grammar, "root", &donor_rng1);
  Sample donor2 = GenerateSample(*grammar, "root", &donor_rng2);
  std::unique_ptr<MutatorSampleContext> ctx1(mutator.CreateSampleContext(&donor1));
  std::unique_ptr<MutatorSampleContext> ctx2(mutator.CreateSampleContext(&donor2));

  SeedPRNG rng(0x51A7E);
  std::vector<Sample*> corpus;
  int runs = 0, validated = 0, changed = 0, deep_local = 0;
  for (int i = 0; i < 128; ++i) {
    Sample out = base;
    bool mutated = mutator.Mutate(&out, &rng, corpus);
    TASK_CHECK(mutated);
    ++runs;
    std::string error;
    TASK_CHECK(ValidateLinkedSample(*grammar, out, &error));
    ++validated;

    auto out_tree = DecodeTree(*grammar, out);
    TASK_CHECK(out_tree);
    std::string out_text = SubtreeText(*grammar, out_tree.get());
    if (out_text != base_text) {
      ++changed;
      if (HasDeepOwnDifference(base_tree.get(), out_tree.get(), 0))
        ++deep_local;
    }
  }
  std::printf("SWEEP linked_mutator runs=%d validated=%d changed=%d "
              "deep_local=%d base=[%s]\n",
              runs, validated, changed, deep_local, base_text.c_str());
  TASK_CHECK(runs == 128);
  TASK_CHECK(validated == 128);
  // The real Mutate loop must produce a healthy number of content changes and
  // most must be rooted at non-root nodes (link propagation makes the paired
  // copies move together; a run that only regenerated the root could not
  // produce this many deep witness changes).
  TASK_CHECK(changed >= 20);
  TASK_CHECK(deep_local >= 12);
  return 0;
}

static int CaseMutatorReplaceLocalPropagates(void) {
  std::unique_ptr<Grammar> grammar = LoadGrammar(G_NESTED, true);
  TASK_CHECK(grammar);
  Sample base = make_sample(*grammar, {0, 0, 0});
  auto root = DecodeTree(*grammar, base);
  TASK_CHECK(root);

  LinkedProbe mutator(grammar.get(), 1.0);
  // Force the candidate to the LAST inner node at path {3,2} (depth 2), exactly
  // like the weighted candidate list would contain it.
  Grammar::TreeNode* target = NodeAt(root.get(), {3, 2});
  TASK_CHECK(target && target->production == 0);
  mutator.PushSingleCandidate(target, 2, {3, 2});

  // One word for the candidate-selection RandReal (0) and one for the
  // replacement rule roll (1 -> inner rule B).
  ScriptPRNG rng({0, 1});
  TASK_CHECK(mutator.RunReplace(root.get(), &rng) == 1);

  Sample out;
  grammar->EncodeSample(root.get(), &out);
  std::string error;
  TASK_CHECK(ValidateLinkedSample(*grammar, out, &error));
  TASK_CHECK(text(*grammar, out) == "RB|BZB|BQ");

  auto out_tree = DecodeTree(*grammar, out);
  for (const auto& path : std::vector<std::vector<size_t> >{
           {1, 0}, {1, 2}, {3, 0}, {3, 2}}) {
    Grammar::TreeNode* node = NodeAt(out_tree.get(), path);
    TASK_CHECK(node && node->production == 1);
    TASK_CHECK(*node->children[0]->string == "B");
  }
  return 0;
}

static int CaseMutatorSpliceReusesLinkedCore(void) {
  std::unique_ptr<Grammar> grammar = LoadGrammar(G_LINK, true);
  TASK_CHECK(grammar);
  Sample base = make_sample(*grammar, {0, 0});   // a|a
  Sample donor = make_sample(*grammar, {0, 1}); // b|b
  auto root = DecodeTree(*grammar, base);
  auto donor_root = DecodeTree(*grammar, donor);
  TASK_CHECK(root && donor_root);

  LinkedProbe mutator(grammar.get(), 1.0);
  mutator.ClearInteresting();
  mutator.AddInteresting(donor_root.get());
  // Force the destination candidate to the second tag at {2}.
  mutator.PushSingleCandidate(root->children[2], 1, {2});

  const std::string donor_before = SampleBytes(donor);
  ScriptPRNG rng({0, 0, 0});
  TASK_CHECK(mutator.RunSplice(root.get(), &rng) == 1);

  Sample out;
  grammar->EncodeSample(root.get(), &out);
  std::string error;
  TASK_CHECK(ValidateLinkedSample(*grammar, out, &error));
  TASK_CHECK(text(*grammar, out) == "b|b");
  TASK_CHECK(LinkedSubtreesEqual(root->children[0], root->children[2]));
  // Stored donor context unchanged.
  TASK_CHECK(SampleBytes(donor) == donor_before);
  TASK_CHECK(SubtreeText(*grammar, donor_root.get()) == "b|b");
  return 0;
}

static int CaseMutatorRepeatEditPropagates(void) {
  std::unique_ptr<Grammar> grammar = LoadGrammar(G_MREP, true);
  TASK_CHECK(grammar);
  uint32_t seed = 0;
  Sample base = FindRepeatSample(*grammar, "root", 0, 2, &seed);
  auto base_root = DecodeTree(*grammar, base);
  Grammar::TreeNode* base_r0 = NodeAt(base_root.get(), {0});
  TASK_CHECK(base_r0 && base_r0->children.size() >= 2);
  const std::string base_r0_text = SubtreeText(*grammar, base_r0);

  int attempts = 0, successes = 0, peer_equal = 0, changed = 0;
  for (int attempt = 0; attempt < 12; ++attempt) {
    auto root = DecodeTree(*grammar, base);  // fresh working tree each attempt
    LinkedProbe mutator(grammar.get(), 1.0);
    mutator.ClearInteresting();
    mutator.FillRepeatCandidates(root.get());
    SeedPRNG rng(2000u + static_cast<uint32_t>(attempt));
    ++attempts;
    if (mutator.RunRepeatMutator(root.get(), &rng) != 1) continue;
    ++successes;

    Sample out;
    grammar->EncodeSample(root.get(), &out);
    std::string error;
    if (!ValidateLinkedSample(*grammar, out, &error)) {
      TASK_CHECK(false);
      return 1;
    }
    auto out_root = DecodeTree(*grammar, out);
    Grammar::TreeNode* r0 = NodeAt(out_root.get(), {0});
    Grammar::TreeNode* r2 = NodeAt(out_root.get(), {2});
    TASK_CHECK(r0 && r2);
    if (LinkedSubtreesEqual(r0, r2)) ++peer_equal;
    if (SubtreeText(*grammar, r0) != base_r0_text) ++changed;
  }
  std::printf("REPEAT_EDIT attempts=%d successes=%d peer_equal=%d changed=%d "
              "base_seed=%u\n", attempts, successes, peer_equal, changed, seed);
  TASK_CHECK(successes > 0);
  TASK_CHECK(peer_equal == successes);  // every successful edit mirrors peers
  TASK_CHECK(changed > 0);             // the repeat editor really changed lists
  return 0;
}

static int CaseMutatorRepeatSpliceMixesDonor(void) {
  std::unique_ptr<Grammar> grammar = LoadGrammar(G_MREP, true);
  TASK_CHECK(grammar);
  uint32_t base_seed = 0, donor_seed = 0;
  Sample base = FindRepeatSample(*grammar, "root", 0, 2, &base_seed);
  // Donor is a standalone <repeat_item> tree: GenerateTree("repeat_item")
  // returns the repeat node itself with ordered <item> children.
  Grammar::TreeNode* donor_tree_raw = nullptr;
  for (uint32_t seed = 1; seed < 200 && !donor_tree_raw; ++seed) {
    SeedPRNG rng(seed);
    Grammar::TreeNode* candidate = grammar->GenerateTree("repeat_item", &rng);
    if (candidate && candidate->children.size() >= 2) {
      donor_tree_raw = candidate;
      donor_seed = seed;
    } else {
      delete candidate;
    }
  }
  TASK_CHECK(donor_tree_raw);
  const std::string donor_text = SubtreeText(*grammar, donor_tree_raw);

  int attempts = 0, successes = 0, peer_equal = 0, donor_mixed = 0;
  for (int attempt = 0; attempt < 12; ++attempt) {
    auto root = DecodeTree(*grammar, base);
    LinkedProbe mutator(grammar.get(), 1.0);
    mutator.ClearInteresting();
    mutator.AddInteresting(donor_tree_raw);
    mutator.FillRepeatCandidates(root.get());
    SeedPRNG rng(7000u + attempt);
    ++attempts;
    if (mutator.RunRepeatSplice(root.get(), &rng) != 1) continue;
    ++successes;

    Sample out;
    grammar->EncodeSample(root.get(), &out);
    std::string error;
    if (!ValidateLinkedSample(*grammar, out, &error)) {
      std::printf("REPEAT_SPLICE validation error: %s\n", error.c_str());
      TASK_CHECK(false);
      return 1;
    }
    auto out_root = DecodeTree(*grammar, out);
    Grammar::TreeNode* r0 = NodeAt(out_root.get(), {0});
    Grammar::TreeNode* r2 = NodeAt(out_root.get(), {2});
    TASK_CHECK(r0 && r2);
    if (LinkedSubtreesEqual(r0, r2)) ++peer_equal;
    std::string r0_text = SubtreeText(*grammar, r0);
    // The mixed list must contain at least one donor child terminal sequence.
    for (size_t i = 0; i < donor_tree_raw->children.size(); ++i) {
      std::string child_text = SubtreeText(*grammar, donor_tree_raw->children[i]);
      if (!child_text.empty() && r0_text.find(child_text) != std::string::npos) {
        ++donor_mixed;
        break;
      }
    }
  }
  delete donor_tree_raw;
  std::printf("REPEAT_SPLICE attempts=%d successes=%d peer_equal=%d "
              "donor_mixed=%d base_seed=%u donor_seed=%u donor=[%s]\n",
              attempts, successes, peer_equal, donor_mixed, base_seed, donor_seed,
              donor_text.c_str());
  TASK_CHECK(successes > 0);
  TASK_CHECK(peer_equal == successes);
  TASK_CHECK(donor_mixed > 0);
  return 0;
}

// ---------------------------------------------------------------------------
// Registration
// ---------------------------------------------------------------------------

const struct task_case task_cases[] = {
    {"linked_edit", "second_copy_retry_isolation", CaseEditSecondCopyRetryIsolation},
    {"linked_edit", "nested_closure_transitive", CaseNestedClosureTransitive},
    {"linked_edit", "same_numeric_id_independent_scopes",
     CaseSameNumericIdIndependentScopes},
    {"linked_edit", "cross_sample_unlinked_scope_isolation",
     CaseCrossSampleUnlinkedScopeIsolation},

    {"linked_codec", "roundtrip_witnesses", CaseCodecRoundtripWitnesses},
    {"linked_codec", "legacy_format_separation", CaseCodecLegacySeparation},
    {"linked_codec", "malformed_inputs_rejected", CaseCodecMalformedInputs},
    {"linked_codec", "wrong_grammar_binding_rejected",
     CaseCodecWrongGrammarBinding},
    {"linked_codec", "group_and_text_mismatch_rejected",
     CaseCodecGroupAndTextMismatch},
    {"linked_codec", "conflicting_ids_rejected_at_read",
     CaseCodecConflictingIDsRejectedAtRead},

    {"linked_mutator", "random_mutate_sweep", CaseMutatorRandomSweep},
    {"linked_mutator", "replace_local_propagates", CaseMutatorReplaceLocalPropagates},
    {"linked_mutator", "splice_reuses_linked_core", CaseMutatorSpliceReusesLinkedCore},
    {"linked_mutator", "repeat_edit_propagates", CaseMutatorRepeatEditPropagates},
    {"linked_mutator", "repeat_splice_mixes_donor", CaseMutatorRepeatSpliceMixesDonor},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
