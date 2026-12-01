/*
Deterministic linked-ID example for the Jackalope grammar generator.

Run via task_support/run.sh target (the fixed consumer links this translation
unit and calls RunLinkedExample with a freshly cleaned output directory).

The example:
  1. loads fixtures/linked.grammar in linked mode,
  2. generates "a|a" by selecting root rule 0 (the id=1 linked production),
  3. encodes and decodes the sample,
  4. splices a "b" tag into the SECOND linked tag via LinkedSplice; the
     per-rule-instance closure propagates the edit to the first tag too,
  5. writes before.sample, after.sample (versioned linked samples with the
     unchanged uint64 target-text prefix) and after.txt containing exactly
     the delivered target bytes "b|b" with no newline.

No browser or network target is involved; only the bundled grammar sources
and the C++17 standard library are used.
*/

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "mutators/grammar/grammar.h"
#include "mutators/grammar/linked_ids.h"
#include "task_support/fixture.h"

int RunLinkedExample(const char* dir) {
  if (!dir || !*dir) {
    std::cerr << "linked_example: missing output directory\n";
    return 1;
  }

  Grammar grammar;
  grammar.SetLinkedIDs(true);
  if (!grammar.Read("fixtures/linked.grammar")) {
    std::cerr << "linked_example: failed to read fixtures/linked.grammar\n";
    return 2;
  }

  // Generate a|a using root rule 0: the first two ScriptPRNG words force the
  // root rule choice and the first <tag> rule choice to index 0 ("a"); the
  // second tag is the id=1 deep copy produced by GenerateTree.
  Sample before;
  {
    ScriptPRNG rng({0, 0});
    Grammar::TreeNode* root = grammar.GenerateTree("root", &rng);
    if (!root) {
      std::cerr << "linked_example: generation of before sample failed\n";
      return 3;
    }
    grammar.EncodeSample(root, &before);
    delete root;
  }

  // Encode/decide round trip before editing.
  {
    std::unique_ptr<Grammar::TreeNode> roundtrip(grammar.DecodeSample(&before));
    if (!roundtrip) {
      std::cerr << "linked_example: decode of before.sample failed\n";
      return 4;
    }
    std::string before_text;
    grammar.ToString(roundtrip.get(), before_text);
    if (before_text != "a|a") {
      std::cerr << "linked_example: expected before text a|a, got "
                << before_text << "\n";
      return 5;
    }
    std::string error;
    if (!ValidateLinkedSample(grammar, before, &error)) {
      std::cerr << "linked_example: before sample invalid: " << error << "\n";
      return 6;
    }
  }

  const std::string dir_path(dir);
  if (!before.Save((dir_path + "/before.sample").c_str())) {
    std::cerr << "linked_example: cannot write before.sample\n";
    return 7;
  }

  // Donor is a single <tag> expanded with tag rule 1 ("b"); its root path is
  // empty. The destination path {2} is root.children[2], the second tag of
  // the linked root rule 0 (root children: tag@0, "|"@1, tag@2).
  Sample donor;
  {
    ScriptPRNG donor_rng({1});
    Grammar::TreeNode* tag_b = grammar.GenerateTree("tag", &donor_rng);
    if (!tag_b) {
      std::cerr << "linked_example: donor generation failed\n";
      return 8;
    }
    grammar.EncodeSample(tag_b, &donor);
    delete tag_b;
  }

  std::string error;
  const std::vector<size_t> second_tag_path = {2};
  const std::vector<size_t> donor_root_path = {};
  if (!LinkedSplice(grammar, &before, second_tag_path, donor, donor_root_path,
                   &error)) {
    std::cerr << "linked_example: LinkedSplice into second tag failed: "
              << error << "\n";
    return 9;
  }

  std::unique_ptr<Grammar::TreeNode> after_tree(grammar.DecodeSample(&before));
  if (!after_tree) {
    std::cerr << "linked_example: decode of after.sample failed\n";
    return 10;
  }
  std::string after_text;
  grammar.ToString(after_tree.get(), after_text);
  if (after_text != "b|b") {
    std::cerr << "linked_example: expected after text b|b, got " << after_text
              << "\n";
    return 11;
  }
  if (!ValidateLinkedSample(grammar, before, &error)) {
    std::cerr << "linked_example: after sample invalid: " << error << "\n";
    return 12;
  }

  if (!before.Save((dir_path + "/after.sample").c_str())) {
    std::cerr << "linked_example: cannot write after.sample\n";
    return 13;
  }

  // Extract the bytes actually delivered to the target: the leading uint64
  // little-endian length followed by the target text. Write them verbatim,
  // with no appended newline.
  if (before.size < 8) {
    std::cerr << "linked_example: after sample has no delivery prefix\n";
    return 14;
  }
  uint64_t delivered_length = 0;
  std::memcpy(&delivered_length, before.bytes, sizeof(delivered_length));
  if (delivered_length > static_cast<uint64_t>(before.size) - 8) {
    std::cerr << "linked_example: delivery prefix length is out of bounds\n";
    return 15;
  }
  std::string delivered(
      reinterpret_cast<const char*>(before.bytes + 8),
      static_cast<size_t>(delivered_length));
  if (delivered != "b|b" || delivered != after_text) {
    std::cerr << "linked_example: delivered text mismatch: " << delivered
              << " vs tree " << after_text << "\n";
    return 16;
  }

  std::ofstream out((dir_path + "/after.txt").c_str(),
                    std::ios::binary | std::ios::trunc);
  if (!out) {
    std::cerr << "linked_example: cannot open after.txt for writing\n";
    return 17;
  }
  out.write(delivered.data(), static_cast<std::streamsize>(delivered.size()));
  out.close();
  if (!out) {
    std::cerr << "linked_example: failed writing after.txt\n";
    return 18;
  }

  std::cout << "LINKED_EXAMPLE wrote before.sample after.sample after.txt "
               "delivered="
            << delivered << "\n";
  return 0;
}
