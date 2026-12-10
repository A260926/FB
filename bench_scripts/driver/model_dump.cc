// Dumps semantic fields of two .model files to locate their difference.
#include <algorithm>
#include <fstream>
#include <iostream>
#include <string>

#include "sentencepiece_processor.h"
#include "sentencepiece_model.pb.h"

namespace sp = sentencepiece;

int main(int argc, char **argv) {
  sp::SentencePieceProcessor a, b;
  if (!a.Load(argv[1]).ok() || !b.Load(argv[2]).ok()) return 2;
  const auto &pa = a.model_proto();
  const auto &pb = b.model_proto();
  std::cout << "pieces a=" << pa.pieces_size() << " b=" << pb.pieces_size()
            << "\n";
  int pdiff = 0;
  for (int i = 0; i < std::min(pa.pieces_size(), pb.pieces_size()); ++i) {
    const auto &x = pa.pieces(i), &y = pb.pieces(i);
    if (x.piece() != y.piece() || x.score() != y.score() ||
        x.type() != y.type()) {
      if (pdiff++ < 5)
        std::cout << "piece diff i=" << i << " a=[" << x.piece() << ","
                  << x.score() << "," << x.type() << "] b=[" << y.piece()
                  << "," << y.score() << "," << y.type() << "]\n";
    }
  }
  std::cout << "piece field diffs=" << pdiff << "\n";
  std::cout << "has_self_test a=" << pa.has_self_test_data()
            << " b=" << pb.has_self_test_data() << "\n";
  if (pa.has_self_test_data() && pb.has_self_test_data()) {
    const auto &sa = pa.self_test_data();
    const auto &sb = pb.self_test_data();
    std::cout << "self_test samples a=" << sa.samples_size()
              << " b=" << sb.samples_size() << "\n";
    int sd = 0;
    for (int i = 0; i < std::min(sa.samples_size(), sb.samples_size()); ++i)
      if (sa.samples(i).SerializeAsString() !=
          sb.samples(i).SerializeAsString())
        ++sd;
    std::cout << "self_test sample diffs=" << sd << "\n";
  }
  std::cout << "trainer_spec equal="
            << (pa.trainer_spec().SerializeAsString() ==
                pb.trainer_spec().SerializeAsString())
            << "\n";
  std::cout << "normalizer_spec equal="
            << (pa.normalizer_spec().SerializeAsString() ==
                pb.normalizer_spec().SerializeAsString())
            << "\n";
  std::cout << "denormalizer_spec equal="
            << (pa.denormalizer_spec().SerializeAsString() ==
                pb.denormalizer_spec().SerializeAsString())
            << "\n";
  return 0;
}
