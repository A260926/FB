// Host controller for the render worker.
//
// Usage: render_session <worker-path> <output-pcm-path>
//
// Starts the worker over two POSIX pipes with fork/exec, drives it with the
// interleaved frame budgets 0/1/7/11 until the worker reports completion,
// and streams the returned s32le PCM straight to the output file.  All
// pipe reads and writes tolerate short transfers and closed pipes.
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

constexpr unsigned kChannels = 2;
constexpr size_t kBytesPerSample = 4;

void put_le32(unsigned char *p, uint32_t v) {
  p[0] = static_cast<unsigned char>(v);
  p[1] = static_cast<unsigned char>(v >> 8);
  p[2] = static_cast<unsigned char>(v >> 16);
  p[3] = static_cast<unsigned char>(v >> 24);
}

uint32_t get_le32(const unsigned char *p) {
  return static_cast<uint32_t>(p[0]) |
         (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

// Writes the whole buffer, retrying on partial writes and EINTR.
bool write_full(int fd, const void *data, size_t len) {
  const auto *p = static_cast<const unsigned char *>(data);
  while (len > 0) {
    ssize_t n = ::write(fd, p, len);
    if (n < 0) {
      if (errno == EINTR) continue;
      return false;
    }
    if (n == 0) return false;
    p += n;
    len -= static_cast<size_t>(n);
  }
  return true;
}

// Reads exactly len bytes.  Returns 0 on success; 1 on clean EOF before any
// byte (the peer closed at a boundary); -1 on a partial read or error.
int read_full(int fd, void *data, size_t len) {
  auto *p = static_cast<unsigned char *>(data);
  size_t got = 0;
  while (got < len) {
    ssize_t n = ::read(fd, p + got, len - got);
    if (n < 0) {
      if (errno == EINTR) continue;
      return -1;
    }
    if (n == 0) return got == 0 ? 1 : -1;
    got += static_cast<size_t>(n);
  }
  return 0;
}

struct Worker {
  int to_child = -1;    // host writes budgets here
  int from_child = -1;  // host reads responses here
  pid_t pid = -1;
};

bool start_worker(const std::string &path, Worker &w) {
  std::array<int, 2> in{};   // host -> child
  std::array<int, 2> out{};  // child -> host
  if (::pipe(in.data()) != 0 || ::pipe(out.data()) != 0) return false;

  w.pid = ::fork();
  if (w.pid < 0) return false;

  if (w.pid == 0) {
    ::dup2(in[0], STDIN_FILENO);
    ::dup2(out[1], STDOUT_FILENO);
    ::close(in[0]);
    ::close(in[1]);
    ::close(out[0]);
    ::close(out[1]);
    ::execl(path.c_str(), path.c_str(), static_cast<char *>(nullptr));
    _exit(127);
  }

  ::close(in[0]);
  ::close(out[1]);
  w.to_child = in[1];
  w.from_child = out[0];
  return true;
}

bool send_budget(const Worker &w, uint32_t budget) {
  unsigned char cmd[4];
  put_le32(cmd, budget);
  return write_full(w.to_child, cmd, sizeof cmd);
}

}  // namespace

int main(int argc, char **argv) {
  if (argc != 3) {
    std::cerr << "usage: " << argv[0] << " <worker-path> <output-pcm-path>\n";
    return 2;
  }
  const std::string worker_path = argv[1];
  const std::string output_path = argv[2];

  Worker worker;
  if (!start_worker(worker_path, worker)) {
    std::cerr << "failed to start worker\n";
    return 3;
  }

  std::ofstream out(output_path, std::ios::binary | std::ios::trunc);
  if (!out) {
    std::cerr << "cannot open output " << output_path << "\n";
    ::close(worker.to_child);
    ::close(worker.from_child);
    return 4;
  }

  const uint32_t budgets[] = {0, 1, 7, 11};
  uint32_t total_frames = 0;
  bool finished = false;
  int rc = 0;

  for (size_t turn = 0; !finished; ++turn) {
    const uint32_t budget = budgets[turn % 4];
    if (!send_budget(worker, budget)) {
      std::cerr << "failed to send budget\n";
      rc = 5;
      break;
    }

    unsigned char header[8];
    int r = read_full(worker.from_child, header, sizeof header);
    if (r != 0) {
      std::cerr << "worker closed mid-response (" << r << ")\n";
      rc = 6;
      break;
    }
    const uint32_t frames = get_le32(header);
    const uint32_t status = get_le32(header + 4);
    if (status > 2) {
      std::cerr << "worker returned invalid status " << status << "\n";
      rc = 7;
      break;
    }
    if (budget == 0 && (frames != 0 || status != 0)) {
      std::cerr << "zero budget must not advance the worker\n";
      rc = 8;
      break;
    }

    const size_t bytes = static_cast<size_t>(frames) * kChannels *
                         kBytesPerSample;
    if (bytes > 0) {
      std::vector<char> pcm(bytes);
      if (read_full(worker.from_child, pcm.data(), bytes) != 0) {
        std::cerr << "short PCM read from worker\n";
        rc = 9;
        break;
      }
      // Stream straight to disk instead of accumulating in the host.
      out.write(pcm.data(), static_cast<std::streamsize>(pcm.size()));
      if (!out) {
        std::cerr << "failed writing output\n";
        rc = 10;
        break;
      }
      total_frames += frames;
    }

    if (status == 2) {
      std::cerr << "worker reported failure\n";
      rc = 11;
      break;
    }
    finished = (status == 1);
  }

  out.flush();
  ::close(worker.to_child);
  ::close(worker.from_child);

  int status = 0;
  if (::waitpid(worker.pid, &status, 0) < 0) {
    std::cerr << "waitpid failed\n";
    return 12;
  }
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    std::cerr << "worker exited abnormally\n";
    return 13;
  }
  if (rc != 0) return rc;

  std::cout << "render_complete frames=" << total_frames
            << " bytes=" << total_frames * kChannels * kBytesPerSample
            << "\n";
  return 0;
}
