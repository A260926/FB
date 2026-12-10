// Deterministic BPE trainer comparison driver. Trains several fixed corpora
// and writes each vocab to $SPM_OUT/<tag>.vocab so the outputs of two trainer
// builds can be diffed.
#include <cstdlib>
#include <iostream>
#include <string>
#include <sys/stat.h>
#include <vector>

#include "bpe_model_trainer.h"
#include "filesystem.h"
#include "sentencepiece_processor.h"
#include "third_party/absl/strings/str_cat.h"
#include "util.h"

namespace sp = sentencepiece;

static void RunTrainer(const std::string &tag,
                       const std::vector<std::string> &input, int size,
                       const std::vector<std::string> &user = {}) {
  const std::string dir =
      sp::util::JoinPath(std::getenv("TMPDIR"), "bpedrv_cmp");
  mkdir(dir.c_str(), 0700);
  const std::string input_file = sp::util::JoinPath(dir, tag + ".input");
  const std::string model_prefix = sp::util::JoinPath(dir, tag + ".model");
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
    std::cerr << "train failed for " << tag << ": " << st.ToString() << "\n";
    std::exit(1);
  }
  sp::SentencePieceProcessor processor;
  if (!processor.Load(model_prefix + ".model").ok()) std::exit(1);
  const auto &model = processor.model_proto();
  const std::string out =
      sp::util::JoinPath(std::getenv("SPM_OUT"), tag + ".vocab");
  auto fp = sp::filesystem::NewWritableFile(out);
  for (int i = 0; i < model.pieces_size(); ++i) {
    fp->WriteLine(absl::StrCat(model.pieces(i).piece(), "\t",
                              model.pieces(i).score()));
  }
}

int main() {
  const char *out = std::getenv("SPM_OUT");
  if (out == nullptr) {
    std::cerr << "set SPM_OUT\n";
    return 2;
  }
  mkdir(out, 0700);
  RunTrainer("abracadabra", {"abracadabra"}, 20);
  RunTrainer("fruits", {"pen", "pineapple", "apple"}, 20);
  RunTrainer("hellohe", {"hellohe"}, 20);
  RunTrainer("userdef", {"pen", "pineapple", "apple"}, 20, {"app"});
  RunTrainer("overlap_a", {"aaaa"}, 8);
  RunTrainer("overlap_x", {"xxxxxxxxxx"}, 12);
  RunTrainer("tie_abba", {"ab", "ba", "ab", "ba"}, 8);
  RunTrainer("weighted", {"abc", "abc", "abd"}, 12);
  RunTrainer("two_sent", {"ab ab", "ab"}, 12);
  RunTrainer("scripts", {"abcαβγ", "αβγabc", "ααββγγ"}, 16);
  RunTrainer("digits", {"a1", "1a", "a12", "12a"}, 10);
  RunTrainer("ws", {"hello world", "world hello", "hello"}, 18);
  RunTrainer("long_dup", {"abababab", "babababa", "abababab"}, 14);
  std::cout << "wrote vocabs to " << out << "\n";
  return 0;
}
