// Standalone deterministic BPE trainer checks (mirrors BPETrainerTest.BasicTest
// plus extra overlapping/tie cases). Prints one line per case.
#include <iostream>
#include <string>
#include <sys/stat.h>
#include <vector>

#include "bpe_model_trainer.h"
#include "filesystem.h"
#include "sentencepiece_processor.h"
#include "sentencepiece_trainer.h"
#include "third_party/absl/strings/str_cat.h"
#include "third_party/absl/strings/str_join.h"
#include "util.h"

namespace sp = sentencepiece;

static std::string RunTrainer(const std::vector<std::string> &input, int size,
                              const std::vector<std::string> &user = {}) {
  const std::string dir = sp::util::JoinPath(std::getenv("TMPDIR"), "bpedrv");
  mkdir(dir.c_str(), 0700);
  const std::string input_file = sp::util::JoinPath(dir, "input");
  const std::string model_prefix = sp::util::JoinPath(dir, "model");
  {
    auto output = sp::filesystem::NewWritableFile(input_file);
    for (const auto &line : input) output->WriteLine(line);
  }
  sp::TrainerSpec trainer_spec;
  trainer_spec.set_model_type(sp::TrainerSpec::BPE);
  trainer_spec.add_input(input_file);
  trainer_spec.set_vocab_size(size - 3);
  trainer_spec.set_model_prefix(model_prefix);
  sp::NormalizerSpec normalizer_spec;
  normalizer_spec.set_name("identity");
  normalizer_spec.set_add_dummy_prefix(false);
  sp::NormalizerSpec denormalizer_spec;
  for (const auto &w : user) trainer_spec.add_user_defined_symbols(w);
  sp::bpe::Trainer trainer(trainer_spec, normalizer_spec, denormalizer_spec);
  auto st = trainer.Train();
  if (!st.ok()) {
    std::cerr << "train failed: " << st.ToString() << "\n";
    std::exit(1);
  }
  sp::SentencePieceProcessor processor;
  if (!processor.Load(model_prefix + ".model").ok()) std::exit(1);
  const auto &model = processor.model_proto();
  std::vector<std::string> pieces;
  for (int i = 3; i < model.pieces_size(); ++i)
    pieces.emplace_back(model.pieces(i).piece());
  return absl::StrJoin(pieces, " ");
}

static int g_fail = 0;
static void Expect(const std::string &got, const std::string &want,
                   const char *name) {
  if (got == want) {
    std::cout << "[ OK ] " << name << "\n";
  } else {
    g_fail = 1;
    std::cout << "[FAIL] " << name << "\n  want: " << want << "\n  got:  "
              << got << "\n";
  }
}

int main() {
  Expect(RunTrainer({"abracadabra"}, 20),
         "ab ra abra ad cad abracad abracadabra ac br a b r c d", "abracadabra");
  Expect(RunTrainer({"pen", "pineapple", "apple"}, 20),
         "ap le app apple en in ine pen p e a l n i", "fruits");
  Expect(RunTrainer({"hellohe"}, 20),
         "he ll llo hello hellohe el lo oh hel ohe e h l o", "hellohe");
  Expect(RunTrainer({"pen", "pineapple", "apple"}, 20, {"app"}),
         "app le en in ine pen pine ne pe e l n p i", "user-defined");
  // Overlapping equal-frequency merges.
  Expect(RunTrainer({"aaaa"}, 8), "aa aaaa aaa a", "aaaa overlap");
  Expect(RunTrainer({"xxxxxxxxxx"}, 12),
         "xx xxxx xxxxxx xxxxxxxx xxxxxxxxx xxxxx xxxxxxx xxxxxxxxx x",
         "x-run overlap");
  // Tie-break across distinct pieces with identical stats.
  Expect(RunTrainer({"ab", "ba", "ab", "ba"}, 8), "ab ba a b", "ab ba tie");
  // Three-sentence weighted case.
  Expect(RunTrainer({"abc", "abc", "abd"}, 10),
         "ab abc abd bc bd a b c d", "weighted");
  return g_fail;
}
