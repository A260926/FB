// connect_race_test.cpp
//
// Tests for the opt-in interleaved (Happy Eyeballs style) connection race in
// httplib::Client. The three entry points required by task_support/driver.cpp
// are:
//   test_schedule  - deterministic scheduling/order/timing with a scripted
//                     race environment and a virtual clock (no real waits, no
//                     DNS, no public black-hole addresses);
//   test_ownership  - real local TCP endpoints through the production race
//                     engine, verifying winner selection and that every
//                     losing/failed descriptor is reclaimed;
//   test_http      - real local HTTP servers: the race-enabled Client talks
//                     to a real server and checks the body, together with the
//                     serial default + keep-alive control, option propagation,
//                     a real forwarding proxy endpoint, a cross-host redirect
//                     and Client::stop() interruption.
//
// The scheduling tests drive the exact production template
// httplib::detail::run_connect_race() with a fake environment; the socket and
// HTTP tests exercise the real implementation.

#include "httplib.h"
#include "task_support/check.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

using httplib::Error;
using httplib::detail::ConnectRaceLaunch;
using httplib::detail::ConnectRaceRound;
using httplib::detail::SocketConnectRaceEnv;
using httplib::detail::interleave_connect_order;
using httplib::detail::run_connect_race;

using clock_point = std::chrono::steady_clock::time_point;
using milliseconds = std::chrono::milliseconds;

template <typename T>
static bool vector_contains(const std::vector<T> &values, const T &value) {
  return std::find(values.begin(), values.end(), value) != values.end();
}

// Builds an expected vector inside a function-call parenthesis so the commas
// of the braced initializer are not split by the function-like Check macro.
template <typename T>
static std::vector<T> vec(std::initializer_list<T> values) {
  return std::vector<T>(values);
}

void note(const std::string &message) {
  std::printf("  race-test: %s\n", message.c_str());
  std::fflush(stdout);
}

// ---------------------------------------------------------------------------
// Fake race environment for test_schedule: a fully scripted world with a
// virtual clock. It implements the same duck-typed environment contract as
// SocketConnectRaceEnv, so run_connect_race() runs its real scheduling loop.
// ---------------------------------------------------------------------------

struct FakeScript {
  bool immediate_fail = false; // launch() returns a synchronous failure
  long long delay_ms = 0;      // completion delay measured from the launch
  bool succeed = true;         // SO_ERROR equivalent for a live attempt
};

struct FakeAttempt {
  size_t candidate = 0;
  long long ready_at_ms = 0;
  bool succeed = true;
  bool reported = false;
  bool closed = false;
};

struct FakeRaceEnv {
  long long now_ms = 0;
  int interrupt_at_ms = -1; // virtual time at which stop() is requested

  std::vector<FakeScript> scripts;
  std::vector<size_t> launch_order;
  std::vector<long long> launch_times_ms;
  std::vector<int> closed_ids;
  std::vector<FakeAttempt> attempts;

  int next_id = 0;
  int live = 0;
  int max_live = 0;

  clock_point now() const { return clock_point{} + milliseconds(now_ms); }

  bool interrupted() const {
    return interrupt_at_ms >= 0 && now_ms >= interrupt_at_ms;
  }

  ConnectRaceLaunch launch(size_t candidate_index) {
    launch_order.push_back(candidate_index);
    launch_times_ms.push_back(now_ms);

    const FakeScript &script = scripts[candidate_index];
    if (script.immediate_fail) {
      // The real environment closes the socket before returning -1.
      return ConnectRaceLaunch{-1, Error::Connection};
    }

    const int id = next_id++;
    attempts.push_back(FakeAttempt{
        candidate_index, now_ms + script.delay_ms, script.succeed});
    ++live;
    if (live > max_live) { max_live = live; }
    return ConnectRaceLaunch{id, Error::Success};
  }

  std::vector<int> wait_ready(milliseconds timeout) {
    // Advance the virtual clock to the earlier of the poll timeout and the
    // next scripted completion, mirroring poll() returning as soon as a
    // socket becomes ready.
    const long long wake_at = now_ms + timeout.count();
    long long target = wake_at;
    for (const FakeAttempt &attempt : attempts) {
      if (!attempt.reported) { target = (std::min)(target, attempt.ready_at_ms); }
    }
    if (target < now_ms) { target = now_ms; }
    now_ms = target;

    std::vector<int> ready;
    for (int id = 0; id < static_cast<int>(attempts.size()); ++id) {
      FakeAttempt &attempt = attempts[id];
      if (!attempt.reported && now_ms >= attempt.ready_at_ms) {
        attempt.reported = true;
        ready.push_back(id);
      }
    }
    return ready;
  }

  Error check_ready(int id) {
    return attempts[id].succeed ? Error::Success : Error::Connection;
  }

  void close(int id) {
    closed_ids.push_back(id);
    if (id >= 0 && id < static_cast<int>(attempts.size()) &&
        !attempts[id].closed) {
      attempts[id].closed = true;
      --live;
    }
  }

  ConnectRaceRound run(const std::vector<size_t> &order,
                       long long deadline_ms, long long stagger_ms,
                       size_t max_in_flight = 2) {
    const clock_point deadline = clock_point{} + milliseconds(deadline_ms);
    return run_connect_race(*this, order, deadline, milliseconds(stagger_ms),
                            max_in_flight);
  }
};

// ---------------------------------------------------------------------------
// Real local TCP helpers for test_ownership.
// ---------------------------------------------------------------------------

static int count_open_socket_fds() {
  int max_fd = static_cast<int>(::sysconf(_SC_OPEN_MAX));
  if (max_fd <= 0 || max_fd > 8192) { max_fd = 8192; }
  int count = 0;
  for (int fd = 0; fd < max_fd; ++fd) {
    int type = 0;
    socklen_t len = sizeof(type);
    if (::getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &len) == 0) {
      ++count;
    }
  }
  return count;
}

static SocketConnectRaceEnv::Candidate ipv4_candidate(int port) {
  SocketConnectRaceEnv::Candidate candidate;
  candidate.family = AF_INET;
  candidate.socktype = SOCK_STREAM;
  candidate.protocol = IPPROTO_IP;
  auto *addr = reinterpret_cast<sockaddr_in *>(&candidate.addr);
  std::memset(addr, 0, sizeof(*addr));
  addr->sin_family = AF_INET;
  addr->sin_port = htons(static_cast<uint16_t>(port));
  if (::inet_pton(AF_INET, "127.0.0.1", &addr->sin_addr) != 1) {
    Check(false);
  }
  candidate.addrlen = static_cast<socklen_t>(sizeof(sockaddr_in));
  return candidate;
}

// A listening loopback TCP endpoint. The kernel completes the handshake for
// incoming connects, so no accept thread is needed to make connect() succeed;
// the fd itself stays open for the lifetime of the helper.
struct RawListener {
  int fd = -1;
  int port = 0;

  bool start() {
    fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) { return false; }
    int one = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
      return false;
    }
    socklen_t len = sizeof(addr);
    if (::getsockname(fd, reinterpret_cast<sockaddr *>(&addr), &len) != 0) {
      return false;
    }
    port = ntohs(addr.sin_port);
    return ::listen(fd, 16) == 0;
  }

  ~RawListener() {
    if (fd >= 0) { ::close(fd); }
  }
};

// A bound but non-listening loopback socket: connections to its port fail
// immediately with ECONNREFUSED. The bound fd is kept open so the endpoint is
// deterministic and included in the fd census baseline.
struct BoundClosedPort {
  int fd = -1;
  int port = 0;

  bool start() {
    fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) { return false; }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
      return false;
    }
    socklen_t len = sizeof(addr);
    if (::getsockname(fd, reinterpret_cast<sockaddr *>(&addr), &len) != 0) {
      return false;
    }
    port = ntohs(addr.sin_port);
    return true;
  }

  ~BoundClosedPort() {
    if (fd >= 0) { ::close(fd); }
  }
};

// ---------------------------------------------------------------------------
// Real HTTP server fixture for test_http.
// ---------------------------------------------------------------------------

struct TestServer {
  httplib::Server server;
  std::thread worker;
  int port = -1;
  std::atomic<int> hits{0};
  std::mutex mutex;
  std::string last_target;

  void start() {
    port = server.bind_to_any_port("127.0.0.1");
    Check(port > 0);
    worker = std::thread([this] { server.listen_after_bind(); });
    server.wait_until_ready();
  }

  ~TestServer() {
    server.stop();
    if (worker.joinable()) { worker.join(); }
  }

  std::string target() {
    std::lock_guard<std::mutex> guard(mutex);
    return last_target;
  }
};

static void install_body_handler(TestServer &srv, const std::string &body) {
  srv.server.Get(R"(.*)",
                 [&srv, body](const httplib::Request &req,
                              httplib::Response &res) {
                   ++srv.hits;
                   {
                     std::lock_guard<std::mutex> guard(srv.mutex);
                     srv.last_target = req.target;
                   }
                   res.set_content(body, "text/plain");
                 });
}

static bool body_equals(const httplib::Result &result,
                        const std::string &expected) {
  return bool(result) && result->status == 200 && result->body == expected;
}

} // namespace

// ===========================================================================
// test_schedule: controllable candidate ordering and virtual-clock scheduling
// ===========================================================================

void test_schedule() {
  note("test_schedule: family interleaving order");

  // v6-led list with two v6 then two v4: alternate, keeping within-family
  // order, starting with the first candidate's family.
  Check(interleave_connect_order(vec<int>({AF_INET6, AF_INET6, AF_INET,
                                            AF_INET})) ==
        vec<size_t>({0, 2, 1, 3}));

  // v4-led counterpart.
  Check(interleave_connect_order(vec<int>({AF_INET, AF_INET, AF_INET6,
                                            AF_INET6})) ==
        vec<size_t>({0, 2, 1, 3}));

  // Already perfectly alternating stays in place.
  Check(interleave_connect_order(vec<int>({AF_INET6, AF_INET, AF_INET6,
                                            AF_INET})) ==
        vec<size_t>({0, 1, 2, 3}));
  Check(interleave_connect_order(vec<int>({AF_INET, AF_INET6, AF_INET,
                                            AF_INET6})) ==
        vec<size_t>({0, 1, 2, 3}));

  // Unequal family counts: the alternation consumes pairs; leftover members of
  // the leading family follow in their original order.
  Check(interleave_connect_order(
            vec<int>({AF_INET6, AF_INET6, AF_INET6, AF_INET})) ==
        vec<size_t>({0, 3, 1, 2}));
  Check(interleave_connect_order(
            vec<int>({AF_INET, AF_INET, AF_INET, AF_INET6})) ==
        vec<size_t>({0, 3, 1, 2}));

  // A single address family (including an explicit AF_INET/AF_INET6 client)
  // simply preserves resolver order.
  Check(interleave_connect_order(vec<int>({AF_INET, AF_INET, AF_INET})) ==
        vec<size_t>({0, 1, 2}));
  Check(interleave_connect_order(vec<int>({AF_INET6, AF_INET6})) ==
        vec<size_t>({0, 1}));

  // Empty input and a non-IP family (AF_UNIX never reaches the race, but the
  // planner keeps a deterministic order for it).
  Check(interleave_connect_order(vec<int>({})).empty());
  {
    const auto order =
        interleave_connect_order(vec<int>({AF_INET6, AF_UNIX, AF_INET}));
    Check(order.size() == 3);
    Check(order[0] == 0); // leading v6 first
    Check(order[1] == 2); // then the other IP family (v4)
    Check(order[2] == 1); // AF_UNIX tail in original order
  }

  note("test_schedule: slow first candidate, second succeeds at 250ms");
  {
    FakeRaceEnv env;
    env.scripts.push_back(FakeScript{false, 1'000'000, false}); // c0 hangs
    env.scripts.push_back(FakeScript{false, 50, true}); // c1 completes 50ms after launch

    const ConnectRaceRound round = env.run({0, 1}, 5'000, 250);

    Check(round.won);
    Check(round.error == Error::Success);
    Check(round.winner_id == 1);
    Check(env.attempts[round.winner_id].candidate == 1);
    Check(env.launch_order == vec<size_t>({0, 1}));
    // First candidate at t=0; the second only after the 250ms stagger because
    // the first route was still waiting.
    Check(env.launch_times_ms == vec<long long>({0, 250}));
    // The slow first attempt was closed when the winner was chosen.
    Check(env.closed_ids == vec<int>({0}));
    Check(env.max_live <= 2);
  }

  note("test_schedule: immediate failures refill back-to-back");
  {
    FakeRaceEnv env;
    for (int i = 0; i < 4; ++i) {
      env.scripts.push_back(FakeScript{true, 0, false}); // synchronous refuse
    }
    env.scripts.push_back(FakeScript{false, 0, true}); // fifth candidate wins

    const ConnectRaceRound round = env.run({0, 1, 2, 3, 4}, 5'000, 250);

    Check(round.won);
    Check(env.attempts[round.winner_id].candidate == 4);
    Check(env.launch_order == vec<size_t>({0, 1, 2, 3, 4}));
    // Immediate failures must not cost an interval each: every launch happens
    // at virtual t=0.
    Check(env.launch_times_ms == vec<long long>({0, 0, 0, 0, 0}));
    Check(env.attempts.size() == 1); // only the winner became a live attempt
    Check(env.closed_ids.empty());
  }

  note("test_schedule: two successes in one poll batch keep earliest rank");
  {
    FakeRaceEnv env;
    // c0 launched at t=0 and completes at t=300; c1 launched at t=250 and
    // completes at t=300 as well, so both are reported by the same wait.
    env.scripts.push_back(FakeScript{false, 300, true});
    env.scripts.push_back(FakeScript{false, 50, true});

    const ConnectRaceRound round = env.run({0, 1}, 5'000, 250);

    Check(round.won);
    Check(round.winner_id == 0); // schedule rank decides the single winner
    Check(env.attempts[0].reported);
    Check(env.attempts[1].reported);
    Check(env.attempts[round.winner_id].candidate == 0);
    // The second success is a loser and must be closed.
    Check(env.closed_ids == vec<int>({1}));
    Check(env.attempts[1].closed);
    Check(!env.attempts[0].closed);
  }

  note("test_schedule: shared deadline ends the round with Timeout");
  {
    FakeRaceEnv env;
    env.scripts.push_back(FakeScript{false, 1'000'000, false});
    env.scripts.push_back(FakeScript{false, 1'000'000, false});

    const ConnectRaceRound round = env.run({0, 1}, 300, 100);

    Check(!round.won);
    Check(round.error == Error::ConnectionTimeout);
    Check(env.launch_order == vec<size_t>({0, 1}));
    Check(env.closed_ids == vec<int>({0, 1}));
    Check(env.attempts[0].closed && env.attempts[1].closed);
  }

  note("test_schedule: stop()/interrupt ends the round with Canceled");
  {
    FakeRaceEnv env;
    env.interrupt_at_ms = 150; // Client::stop() flips at virtual t=150
    env.scripts.push_back(FakeScript{false, 1'000'000, true});

    const ConnectRaceRound round = env.run({0}, 5'000, 250);

    Check(!round.won);
    Check(round.error == Error::Canceled);
    Check(env.closed_ids == vec<int>({0}));
    Check(env.attempts[0].closed);
  }

  note("test_schedule: at most two sockets wait even with many candidates");
  {
    FakeRaceEnv env;
    for (int i = 0; i < 6; ++i) {
      env.scripts.push_back(FakeScript{false, 1'000'000, false});
    }

    const ConnectRaceRound round = env.run({0, 1, 2, 3, 4, 5}, 1'000, 100);

    Check(!round.won);
    Check(round.error == Error::ConnectionTimeout);
    Check(env.launch_order.size() == 2); // cap of two in flight
    Check(env.max_live == 2);
    Check(env.closed_ids.size() == 2);
  }

  note("test_schedule: async failure frees a slot and refills immediately");
  {
    FakeRaceEnv env;
    // c0 fails quickly at virtual t=20; c1 is its immediate replacement and
    // hangs; c2 is the next staggered candidate and wins.
    env.scripts.push_back(FakeScript{false, 20, false});
    env.scripts.push_back(FakeScript{false, 1'000'000, true});
    env.scripts.push_back(FakeScript{false, 0, true});

    const ConnectRaceRound round = env.run({0, 1, 2}, 5'000, 250);

    Check(round.won);
    Check(env.attempts[round.winner_id].candidate == 2);
    Check(env.launch_order == vec<size_t>({0, 1, 2}));
    Check(env.launch_times_ms[0] == 0);
    // The freed slot is refilled when the failure is observed (t=20), not
    // after waiting out the 250ms stagger interval.
    Check(env.launch_times_ms[1] == 20);
    Check(env.launch_times_ms[1] < 250);
    Check(vector_contains(env.closed_ids, 0)); // c0 reclaimed
    Check(vector_contains(env.closed_ids, 1)); // slow c1 closed when c2 wins
  }
}

// ===========================================================================
// test_ownership: real sockets, winner identity and descriptor reclamation
// ===========================================================================

void test_ownership() {
  note("test_ownership: two real successes in one round keep one socket");
  {
    RawListener first;
    RawListener second;
    Check(first.start());
    Check(second.start());
    Check(first.port > 0 && second.port > 0);

    const int sockets_before = count_open_socket_fds();
    Check(sockets_before >= 2);

    std::atomic<int> option_calls{0};
    std::atomic<int> nodelay_calls{0};
    Error error = Error::Unknown;

    std::vector<SocketConnectRaceEnv::Candidate> candidates = {
        ipv4_candidate(first.port), ipv4_candidate(second.port)};

    SocketConnectRaceEnv env(
        candidates, /*tcp_nodelay=*/true, /*ipv6_v6only=*/true,
        [&](socket_t sock) {
          ++option_calls;
          int value = 0;
          socklen_t len = sizeof(value);
          if (::getsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &value, &len) == 0 &&
              value == 1) {
            ++nodelay_calls;
          }
        },
        /*intf=*/std::string(), /*interrupted=*/nullptr, error);

    // stagger=0 makes both candidates launch before the first poll, so the
    // loopback completes both in the same ready batch.
    const ConnectRaceRound round =
        run_connect_race(env, {0, 1},
                         std::chrono::steady_clock::now() +
                             std::chrono::seconds(10),
                         milliseconds(0), 2);

    Check(round.won);
    Check(round.error == Error::Success);
    Check(round.winner_id == 0); // earliest schedule rank wins
    Check(option_calls.load() == 2); // socket_options ran for every socket
    Check(nodelay_calls.load() == 2); // TCP_NODELAY set before the callback

    socket_t winner = env.take_winner(round.winner_id);
    Check(winner != INVALID_SOCKET);

    // The winner is connected to the first listener (schedule rank 0).
    sockaddr_storage peer{};
    socklen_t peer_len = sizeof(peer);
    Check(::getpeername(winner, reinterpret_cast<sockaddr *>(&peer),
                        &peer_len) == 0);
    Check(peer.ss_family == AF_INET);
    Check(ntohs(reinterpret_cast<sockaddr_in *>(&peer)->sin_port) ==
          first.port);

    // The losing success socket was closed by the round; the winner slot was
    // transferred out of the environment.
    Check(env.attempts().size() == 2);
    Check(env.attempts()[1].sock == INVALID_SOCKET);
    Check(env.attempts()[0].sock == INVALID_SOCKET);

    // Prove the retained winner is a fully working connected socket: a
    // one-shot acceptor on the first listener echoes a payload.
    std::atomic<bool> accepted{false};
    std::thread echo_thread([&] {
      sockaddr_in client_addr{};
      socklen_t client_len = sizeof(client_addr);
      int conn = ::accept(first.fd,
                          reinterpret_cast<sockaddr *>(&client_addr),
                          &client_len);
      if (conn < 0) { return; }
      accepted.store(true);
      char buffer[32];
      ssize_t n = ::read(conn, buffer, sizeof(buffer));
      if (n > 0) { ::write(conn, buffer, static_cast<size_t>(n)); }
      ::close(conn);
    });

    httplib::detail::set_nonblocking(winner, false);
    const char payload[] = "race-winner-ok";
    const size_t payload_len = std::strlen(payload);
    Check(::send(winner, payload, payload_len, 0) ==
          static_cast<ssize_t>(payload_len));
    char echo[32]{};
    ssize_t received = ::recv(winner, echo, sizeof(echo) - 1, 0);
    Check(received == static_cast<ssize_t>(payload_len));
    Check(std::string(echo, static_cast<size_t>(received)) == payload);

    echo_thread.join();
    Check(accepted.load());
    ::close(winner);

    // Every race descriptor is gone; only the two listeners remain.
    Check(count_open_socket_fds() == sockets_before);
  }

  note("test_ownership: all candidates refused reclaims every socket");
  {
    BoundClosedPort dead[4];
    for (auto &endpoint : dead) { Check(endpoint.start()); }

    const int sockets_before = count_open_socket_fds();

    std::vector<SocketConnectRaceEnv::Candidate> candidates;
    for (const auto &endpoint : dead) {
      candidates.push_back(ipv4_candidate(endpoint.port));
    }

    Error error = Error::Unknown;
    SocketConnectRaceEnv env(candidates, false, false, nullptr, std::string(),
                             nullptr, error);

    const ConnectRaceRound round =
        run_connect_race(env, {0, 1, 2, 3},
                         std::chrono::steady_clock::now() +
                             std::chrono::seconds(10),
                         milliseconds(250), 2);

    Check(!round.won);
    Check(round.error == Error::Connection);
    for (const auto &attempt : env.attempts()) {
      Check(attempt.sock == INVALID_SOCKET);
    }
    // No leaked descriptor from the race round.
    Check(count_open_socket_fds() == sockets_before);
  }

  note("test_ownership: racing entry returns a finalized usable socket");
  {
    RawListener listener;
    Check(listener.start());

    Error error = Error::Unknown;
    // Production entry point with a single numeric candidate; it must apply
    // the read/write timeouts and return a blocking connected socket.
    socket_t sock = httplib::detail::create_client_socket_racing(
        "127.0.0.1", std::string(), listener.port, AF_INET,
        /*tcp_nodelay=*/true, /*ipv6_v6only=*/true, nullptr,
        /*conn sec/usec=*/5, 0,
        /*read sec/usec=*/3, 0,
        /*write sec/usec=*/4, 0,
        std::string(), milliseconds(250), error,
        /*interrupted=*/nullptr);

    Check(sock != INVALID_SOCKET);
    Check(error == Error::Success);

    timeval read_timeout{};
    socklen_t read_len = sizeof(read_timeout);
    Check(::getsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &read_timeout,
                       &read_len) == 0);
    Check(read_timeout.tv_sec == 3);
    timeval write_timeout{};
    socklen_t write_len = sizeof(write_timeout);
    Check(::getsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &write_timeout,
                       &write_len) == 0);
    Check(write_timeout.tv_sec == 4);

    // The socket is blocking again (a zero poll would indicate non-blocking
    // is still set); a write to the listening endpoint succeeds.
    const char data[] = "finalized";
    Check(::send(sock, data, sizeof(data) - 1, 0) ==
          static_cast<ssize_t>(sizeof(data) - 1));
    ::close(sock);
  }
}

// ===========================================================================
// test_http: real local HTTP service, Client wiring, proxy and redirects
// ===========================================================================

void test_http() {
  const std::string serial_body = "SERIAL-KEEPALIVE-BODY-0123456789";
  const std::string race_body = "RACE-DIRECT-BODY-ABCDEFGHIJKLMNOP";

  note("test_http: default serial path and keep-alive reuse");
  {
    TestServer srv;
    install_body_handler(srv, serial_body);
    srv.start();

    std::atomic<int> opens{0};
    httplib::Client cli("127.0.0.1", srv.port);
    // No set_interleaved_connect(): the serial path must remain the default.
    cli.set_address_family(AF_INET);
    cli.set_interface("127.0.0.1");
    cli.set_connection_timeout(5);
    cli.set_read_timeout(5);
    cli.set_write_timeout(5);
    cli.set_keep_alive(true);
    cli.set_socket_options([&](socket_t) { ++opens; });

    for (int call = 0; call < 2; ++call) {
      auto result = cli.Get("/bytes");
      Check(body_equals(result, serial_body));
    }
    // Two requests over one keep-alive connection: exactly one socket open,
    // no re-resolution or racing on the reused connection.
    Check(opens.load() == 1);
    Check(srv.hits.load() == 2);
    cli.stop();
  }

  note("test_http: race-enabled direct client honors every socket setting");
  {
    TestServer srv;
    install_body_handler(srv, race_body);
    srv.start();

    std::atomic<int> opens{0};
    std::atomic<int> nodelay_ok{0};
    httplib::Client cli("asset.race.test", srv.port);
    // Numeric address mapping feeds the AI_NUMERICHOST candidate path.
    cli.set_direct_hostname_addr_map(
        {{"asset.race.test", "127.0.0.1"}});
    cli.set_address_family(AF_INET);
    cli.set_interface("127.0.0.1");
    cli.set_tcp_nodelay(true);
    cli.set_connection_timeout(5);
    cli.set_read_timeout(3);
    cli.set_write_timeout(4);
    cli.set_keep_alive(true);
    cli.set_interleaved_connect(true, milliseconds(250));
    cli.set_socket_options([&](socket_t sock) {
      ++opens;
      int value = 0;
      socklen_t len = sizeof(value);
      if (::getsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &value, &len) == 0 &&
          value == 1) {
        ++nodelay_ok;
      }
    });

    auto result = cli.Get("/race-body");
    Check(body_equals(result, race_body));
    Check(srv.hits.load() == 1);
    Check(opens.load() >= 1);
    Check(nodelay_ok.load() == opens.load());

    // The winner's read/write timeouts must be the client's configured ones.
    socket_t live = cli.socket();
    Check(live != INVALID_SOCKET);
    timeval tv{};
    socklen_t len = sizeof(tv);
    Check(::getsockopt(live, SOL_SOCKET, SO_RCVTIMEO, &tv, &len) == 0);
    Check(tv.tv_sec == 3);
    Check(::getsockopt(live, SOL_SOCKET, SO_SNDTIMEO, &tv, &len) == 0);
    Check(tv.tv_sec == 4);

    cli.stop();
  }

  note("test_http: race against localhost dual-stack resolution");
  {
    TestServer srv;
    install_body_handler(srv, race_body);
    srv.start(); // bound to 127.0.0.1 (IPv4 only)

    httplib::Client cli("localhost", srv.port);
    cli.set_connection_timeout(5);
    cli.set_read_timeout(5);
    cli.set_write_timeout(5);
    cli.set_interleaved_connect(true, milliseconds(20));

    auto result = cli.Get("/localhost-route");
    // Whether getaddrinfo lists ::1 first (refused on this IPv4-only server)
    // or 127.0.0.1 first, the race must deliver the body from the real server.
    Check(body_equals(result, race_body));
    Check(srv.hits.load() == 1);
    cli.stop();
  }

  note("test_http: race connects to an HTTP proxy endpoint and keeps proxy flow");
  {
    const std::string origin_body = "ORIGIN-BEHIND-PROXY-BODY";
    TestServer origin;
    install_body_handler(origin, origin_body);
    origin.start();

    TestServer proxy;
    // A minimal real forward proxy for plain HTTP: the race client connects to
    // this TCP endpoint, sends the absolute-form request, and this handler
    // forwards to the local origin over an ordinary client.
    proxy.server.Get(R"(.*)",
                     [&](const httplib::Request &req,
                         httplib::Response &res) {
                       ++proxy.hits;
                       {
                         std::lock_guard<std::mutex> guard(proxy.mutex);
                         proxy.last_target = req.target;
                       }
                       httplib::Client upstream("127.0.0.1", origin.port);
                       upstream.set_connection_timeout(5);
                       upstream.set_read_timeout(5);
                       auto upstream_result = upstream.Get("/origin-path");
                       if (upstream_result &&
                           upstream_result->status == 200) {
                         res.status = 200;
                         res.set_content(upstream_result->body,
                                         "text/plain");
                       } else {
                         res.status = 502;
                         res.set_content("proxy upstream failure",
                                         "text/plain");
                       }
                     });
    proxy.start();

    std::atomic<int> opens{0};
    httplib::Client cli("origin.example", 80);
    cli.set_proxy("127.0.0.1", proxy.port);
    cli.set_connection_timeout(5);
    cli.set_read_timeout(5);
    cli.set_write_timeout(5);
    cli.set_interleaved_connect(true, milliseconds(250));
    cli.set_socket_options([&](socket_t) { ++opens; });

    auto result = cli.Get("/origin-path");
    Check(body_equals(result, origin_body));
    Check(proxy.hits.load() == 1);
    Check(proxy.target().find("origin.example") != std::string::npos);
    Check(origin.hits.load() == 1);
    Check(opens.load() >= 1);
    cli.stop();
  }

  note("test_http: cross-host redirect client inherits the race setting");
  {
    const std::string final_body = "FINAL-CROSS-HOST-BODY";
    TestServer target;
    target.server.Get(R"(/final)",
                       [&](const httplib::Request &,
                           httplib::Response &res) {
                         ++target.hits;
                         res.set_content(final_body, "text/plain");
                       });
    target.start();

    TestServer redirector;
    redirector.server.Get(
        R"(/go)", [&](const httplib::Request &, httplib::Response &res) {
          ++redirector.hits;
          res.status = 302;
          res.set_header(
              "Location",
              "http://127.0.0.1:" + std::to_string(target.port) + "/final");
        });
    redirector.start();

    std::atomic<int> opens{0};
    httplib::Client cli("127.0.0.1", redirector.port);
    cli.set_follow_location(true);
    cli.set_connection_timeout(5);
    cli.set_read_timeout(5);
    cli.set_interleaved_connect(true, milliseconds(250));
    cli.set_socket_options([&](socket_t) { ++opens; });

    auto result = cli.Get("/go");
    Check(body_equals(result, final_body));
    Check(redirector.hits.load() == 1);
    Check(target.hits.load() == 1);
    // The redirect creates a new ClientImpl (cross-port host); the copied
    // socket_options callback (and the copied race setting) opens the target
    // connection through the same wiring.
    Check(opens.load() == 2);
    cli.stop();
  }

  note("test_http: Client::stop() interrupts an in-flight raced request");
  {
    TestServer srv;
    std::mutex sync_mutex;
    std::condition_variable sync_cv;
    bool handler_entered = false;
    bool release_handler = false;

    srv.server.Get(R"(/slow)",
                    [&](const httplib::Request &,
                        httplib::Response &res) {
                      {
                        std::lock_guard<std::mutex> guard(sync_mutex);
                        handler_entered = true;
                      }
                      sync_cv.notify_all();
                      {
                        std::unique_lock<std::mutex> guard(sync_mutex);
                        sync_cv.wait_for(guard, std::chrono::seconds(5),
                                         [&] { return release_handler; });
                      }
                      res.set_content("late", "text/plain");
                    });
    srv.start();

    httplib::Client cli("127.0.0.1", srv.port);
    cli.set_connection_timeout(5);
    cli.set_read_timeout(10);
    cli.set_write_timeout(10);
    cli.set_interleaved_connect(true, milliseconds(250));

    std::mutex done_mutex;
    std::condition_variable done_cv;
    bool caller_done = false;
    bool transport_ok = true;
    Error caller_error = Error::Success;

    std::thread caller([&] {
      auto result = cli.Get("/slow");
      {
        std::lock_guard<std::mutex> guard(done_mutex);
        transport_ok = bool(result);
        caller_error = result.error();
        caller_done = true;
      }
      done_cv.notify_all();
    });

    {
      std::unique_lock<std::mutex> guard(sync_mutex);
      Check(sync_cv.wait_for(guard, std::chrono::seconds(5),
                             [&] { return handler_entered; }));
    }
    Check(handler_entered);

    // The request is being answered by the handler; stop() must tear down the
    // raced connection through the existing stop/shutdown path.
    cli.stop();

    {
      std::unique_lock<std::mutex> guard(done_mutex);
      Check(done_cv.wait_for(guard, std::chrono::seconds(5),
                             [&] { return caller_done; }));
    }
    Check(caller_done);
    Check(!transport_ok);
    Check(caller_error != Error::Success);

    {
      std::lock_guard<std::mutex> guard(sync_mutex);
      release_handler = true;
    }
    sync_cv.notify_all();
    caller.join();
  }
}
