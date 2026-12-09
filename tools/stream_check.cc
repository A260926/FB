// stream_check: decode raw Snappy blocks through both the string API and the
// Source/Sink API (input handed over in fixed-size pieces, output consumed by a
// plain Sink), and report verdicts and CPU time for each path.
//
//   stream_check [-f piece_bytes] [-r repeats] file.sz...
#include <sys/resource.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "snappy-sinksource.h"
#include "snappy.h"

namespace {

class PieceSource : public snappy::Source {
 public:
  PieceSource(const std::string& data, size_t piece) {
    for (size_t pos = 0; pos < data.size(); pos += piece)
      pieces_.push_back(data.substr(pos, piece));
    left_ = data.size();
  }
  size_t Available() const override { return left_; }
  const char* Peek(size_t* len) override {
    while (idx_ < pieces_.size() && off_ == pieces_[idx_].size()) {
      ++idx_;
      off_ = 0;
    }
    if (idx_ == pieces_.size()) {
      *len = 0;
      return nullptr;
    }
    *len = pieces_[idx_].size() - off_;
    return pieces_[idx_].data() + off_;
  }
  void Skip(size_t n) override {
    left_ -= n;
    while (n > 0) {
      size_t r = pieces_[idx_].size() - off_;
      if (n < r) {
        off_ += n;
        return;
      }
      n -= r;
      ++idx_;
      off_ = 0;
    }
  }

 private:
  std::vector<std::string> pieces_;
  size_t idx_ = 0, off_ = 0, left_ = 0;
};

class StringSink : public snappy::Sink {
 public:
  void Append(const char* data, size_t n) override { out.append(data, n); }
  std::string out;
};

double CpuSeconds() {
  struct rusage ru;
  getrusage(RUSAGE_SELF, &ru);
  return ru.ru_utime.tv_sec + ru.ru_utime.tv_usec / 1e6 + ru.ru_stime.tv_sec +
         ru.ru_stime.tv_usec / 1e6;
}

}  // namespace

int main(int argc, char** argv) {
  size_t piece = 4096;
  int repeats = 20;
  int i = 1;
  for (; i < argc && argv[i][0] == '-'; i += 2) {
    if (i + 1 >= argc) break;
    if (std::strcmp(argv[i], "-f") == 0) piece = std::strtoul(argv[i + 1], nullptr, 10);
    if (std::strcmp(argv[i], "-r") == 0) repeats = std::atoi(argv[i + 1]);
  }
  if (piece == 0) piece = 1;
  for (; i < argc; i++) {
    FILE* f = std::fopen(argv[i], "rb");
    if (!f) {
      std::printf("%s: cannot open\n", argv[i]);
      continue;
    }
    std::string data;
    char buf[1 << 16];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) data.append(buf, n);
    std::fclose(f);

    size_t declared = 0;
    bool have_len = snappy::GetUncompressedLength(data.data(), data.size(), &declared);
    bool valid = snappy::IsValidCompressedBuffer(data.data(), data.size());

    std::string flat;
    bool flat_ok = false;
    double t0 = CpuSeconds();
    for (int r = 0; r < repeats; r++) {
      flat.clear();
      flat_ok = snappy::Uncompress(data.data(), data.size(), &flat);
    }
    double flat_cpu = (CpuSeconds() - t0) / repeats;

    bool stream_ok = false;
    std::string streamed;
    t0 = CpuSeconds();
    for (int r = 0; r < repeats; r++) {
      PieceSource src(data, piece);
      StringSink sink;
      stream_ok = snappy::Uncompress(&src, &sink);
      streamed.swap(sink.out);
    }
    double stream_cpu = (CpuSeconds() - t0) / repeats;

    std::printf("%s: %zu bytes in, declared %s%zu, valid=%s\n", argv[i],
                data.size(), have_len ? "" : "?", declared, valid ? "yes" : "no");
    std::printf("  string API : %s, %zu bytes, %.3f ms\n",
                flat_ok ? "ok" : "rejected", flat_ok ? flat.size() : 0,
                flat_cpu * 1e3);
    std::printf("  Source/Sink: %s, %zu bytes, %.3f ms (pieces of %zu bytes)\n",
                stream_ok ? "ok" : "rejected", streamed.size(), stream_cpu * 1e3,
                piece);
    if (flat_ok && stream_ok && flat != streamed)
      std::printf("  MISMATCH between string API and Source/Sink output\n");
  }
  return 0;
}
