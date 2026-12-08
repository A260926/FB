// Replays a deterministic put/delete workload while readers hold rotating
// snapshots, then checks every read against an in-memory model and reports
// how many bytes the DB wrote to disk.
//
// Usage: snapshot_churn <dbdir> [key=value ...]
//   seed, ops, keys, value, del_pct, snap_every, snap_hold, long_every,
//   check_every, write_buffer, file_size

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <utility>

#include "leveldb/db.h"
#include "leveldb/env.h"
#include "leveldb/options.h"

namespace {

std::atomic<uint64_t> g_bytes_written{0};

class CountingFile : public leveldb::WritableFile {
 public:
  explicit CountingFile(leveldb::WritableFile* f) : f_(f) {}
  ~CountingFile() override { delete f_; }
  leveldb::Status Append(const leveldb::Slice& data) override {
    g_bytes_written.fetch_add(data.size(), std::memory_order_relaxed);
    return f_->Append(data);
  }
  leveldb::Status Close() override { return f_->Close(); }
  leveldb::Status Flush() override { return f_->Flush(); }
  // Durability is not under test here; skip fsync to keep the replay fast.
  leveldb::Status Sync() override { return f_->Flush(); }

 private:
  leveldb::WritableFile* f_;
};

// Counts bytes appended to every file and runs background work on its own
// thread so the replay can wait for the DB to go idle after each step. That
// makes the sequence of flushes and compactions a function of the workload
// alone, independent of machine speed.
class CountingEnv : public leveldb::EnvWrapper {
 public:
  explicit CountingEnv(leveldb::Env* base)
      : leveldb::EnvWrapper(base), worker_([this] { Loop(); }) {}
  ~CountingEnv() override {
    {
      std::lock_guard<std::mutex> l(mu_);
      stop_ = true;
    }
    cv_.notify_all();
    worker_.join();
  }

  void Schedule(void (*fn)(void*), void* arg) override {
    std::lock_guard<std::mutex> l(mu_);
    queue_.emplace_back(fn, arg);
    cv_.notify_all();
  }

  void WaitIdle() {
    std::unique_lock<std::mutex> l(mu_);
    cv_.wait(l, [this] { return queue_.empty() && !running_; });
  }

  leveldb::Status NewWritableFile(const std::string& fname,
                                  leveldb::WritableFile** result) override {
    leveldb::WritableFile* f = nullptr;
    leveldb::Status s = target()->NewWritableFile(fname, &f);
    *result = s.ok() ? new CountingFile(f) : nullptr;
    return s;
  }
  leveldb::Status NewAppendableFile(const std::string& fname,
                                    leveldb::WritableFile** result) override {
    leveldb::WritableFile* f = nullptr;
    leveldb::Status s = target()->NewAppendableFile(fname, &f);
    *result = s.ok() ? new CountingFile(f) : nullptr;
    return s;
  }

 private:
  void Loop() {
    std::unique_lock<std::mutex> l(mu_);
    while (true) {
      cv_.wait(l, [this] { return stop_ || !queue_.empty(); });
      if (queue_.empty()) return;
      auto job = queue_.front();
      queue_.pop_front();
      running_ = true;
      l.unlock();
      job.first(job.second);
      l.lock();
      running_ = false;
      cv_.notify_all();
    }
  }

  std::mutex mu_;
  std::condition_variable cv_;
  std::deque<std::pair<void (*)(void*), void*>> queue_;
  bool running_ = false;
  bool stop_ = false;
  std::thread worker_;
};

struct Params {
  uint64_t seed = 1;
  int ops = 60000;
  int keys = 500;
  int value = 100;
  int del_pct = 30;
  int snap_every = 500;
  int snap_hold = 1000;
  int long_every = 20000;
  int check_every = 10000;
  int write_buffer = 64 << 10;
  int file_size = 64 << 10;
};

struct HeldSnapshot {
  const leveldb::Snapshot* snap;
  std::map<std::string, std::string> view;
  int release_at;
};

struct Counts {
  long resurrected = 0;  // model says absent, DB returns a value
  long stale = 0;        // both present, values differ
  long lost = 0;         // model says present, DB says absent
  long errors = 0;       // non-NotFound error status
  long total() const { return resurrected + stale + lost + errors; }
};

std::string KeyOf(int i) {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "key%08d", i);
  return buf;
}

void Compare(const std::map<std::string, std::string>& model,
             leveldb::DB* db, const leveldb::Snapshot* snap, int nkeys,
             Counts* c) {
  leveldb::ReadOptions ro;
  ro.snapshot = snap;
  for (int i = 0; i < nkeys; i++) {
    std::string k = KeyOf(i), v;
    leveldb::Status s = db->Get(ro, k, &v);
    auto it = model.find(k);
    if (s.IsNotFound()) {
      if (it != model.end()) c->lost++;
    } else if (!s.ok()) {
      c->errors++;
    } else if (it == model.end()) {
      c->resurrected++;
    } else if (it->second != v) {
      c->stale++;
    }
  }
}

void Scan(const std::map<std::string, std::string>& model, leveldb::DB* db,
          Counts* c) {
  std::unique_ptr<leveldb::Iterator> it(db->NewIterator(leveldb::ReadOptions()));
  auto m = model.begin();
  for (it->SeekToFirst(); it->Valid(); it->Next()) {
    std::string k = it->key().ToString();
    while (m != model.end() && m->first < k) {
      c->lost++;
      ++m;
    }
    if (m != model.end() && m->first == k) {
      if (m->second != it->value().ToString()) c->stale++;
      ++m;
    } else {
      c->resurrected++;
    }
  }
  for (; m != model.end(); ++m) c->lost++;
  if (!it->status().ok()) c->errors++;
}

bool ParseArg(const char* a, Params* p) {
  const char* eq = std::strchr(a, '=');
  if (eq == nullptr) return false;
  std::string k(a, eq - a);
  long long v = std::atoll(eq + 1);
  if (k == "seed") p->seed = v;
  else if (k == "ops") p->ops = v;
  else if (k == "keys") p->keys = v;
  else if (k == "value") p->value = v;
  else if (k == "del_pct") p->del_pct = v;
  else if (k == "snap_every") p->snap_every = v;
  else if (k == "snap_hold") p->snap_hold = v;
  else if (k == "long_every") p->long_every = v;
  else if (k == "check_every") p->check_every = v;
  else if (k == "write_buffer") p->write_buffer = v;
  else if (k == "file_size") p->file_size = v;
  else return false;
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s <dbdir> [key=value ...]\n", argv[0]);
    return 2;
  }
  std::string dbname = argv[1];
  Params p;
  for (int i = 2; i < argc; i++) {
    if (!ParseArg(argv[i], &p)) {
      std::fprintf(stderr, "bad argument: %s\n", argv[i]);
      return 2;
    }
  }

  CountingEnv env(leveldb::Env::Default());
  leveldb::Options opt;
  opt.create_if_missing = true;
  opt.env = &env;
  opt.write_buffer_size = p.write_buffer;
  opt.max_file_size = p.file_size;
  leveldb::DestroyDB(dbname, opt);
  g_bytes_written = 0;

  leveldb::DB* db = nullptr;
  leveldb::Status s = leveldb::DB::Open(opt, dbname, &db);
  if (!s.ok()) {
    std::fprintf(stderr, "open: %s\n", s.ToString().c_str());
    return 1;
  }

  std::mt19937_64 rng(p.seed);
  std::map<std::string, std::string> model;
  std::deque<HeldSnapshot> held;
  HeldSnapshot long_snap{nullptr, {}, 0};
  Counts c;
  uint64_t user_bytes = 0;
  std::string val(p.value, 'x');
  leveldb::WriteOptions wo;

  for (int op = 1; op <= p.ops; op++) {
    std::string k = KeyOf(rng() % p.keys);
    if (static_cast<int>(rng() % 100) < p.del_pct) {
      s = db->Delete(wo, k);
      model.erase(k);
      user_bytes += k.size();
    } else {
      for (int j = 0; j < p.value; j++) val[j] = 'a' + (rng() % 26);
      s = db->Put(wo, k, val);
      model[k] = val;
      user_bytes += k.size() + val.size();
    }
    if (!s.ok()) {
      std::fprintf(stderr, "write: %s\n", s.ToString().c_str());
      return 1;
    }
    env.WaitIdle();

    if (p.snap_every > 0 && op % p.snap_every == 0) {
      held.push_back({db->GetSnapshot(), model, op + p.snap_hold});
    }
    while (!held.empty() && held.front().release_at <= op) {
      Compare(held.front().view, db, held.front().snap, p.keys, &c);
      db->ReleaseSnapshot(held.front().snap);
      held.pop_front();
    }
    if (p.long_every > 0 && op % p.long_every == 0) {
      if (long_snap.snap != nullptr) {
        Compare(long_snap.view, db, long_snap.snap, p.keys, &c);
        db->ReleaseSnapshot(long_snap.snap);
      }
      long_snap = {db->GetSnapshot(), model, 0};
    }
    if (p.check_every > 0 && op % p.check_every == 0) {
      Scan(model, db, &c);
    }
    env.WaitIdle();
  }

  for (auto& h : held) {
    Compare(h.view, db, h.snap, p.keys, &c);
    db->ReleaseSnapshot(h.snap);
  }
  if (long_snap.snap != nullptr) {
    Compare(long_snap.view, db, long_snap.snap, p.keys, &c);
    db->ReleaseSnapshot(long_snap.snap);
  }
  Scan(model, db, &c);
  Compare(model, db, nullptr, p.keys, &c);
  uint64_t written = g_bytes_written.load();

  delete db;
  db = nullptr;
  s = leveldb::DB::Open(opt, dbname, &db);
  if (!s.ok()) {
    std::fprintf(stderr, "reopen: %s\n", s.ToString().c_str());
    return 1;
  }
  Scan(model, db, &c);
  delete db;

  std::printf(
      "ops=%d keys=%d mismatches=%ld resurrected=%ld stale=%ld lost=%ld "
      "errors=%ld user_bytes=%llu bytes_written=%llu write_amp=%.3f\n",
      p.ops, p.keys, c.total(), c.resurrected, c.stale, c.lost, c.errors,
      (unsigned long long)user_bytes, (unsigned long long)written,
      user_bytes ? double(written) / double(user_bytes) : 0.0);
  return 0;
}
