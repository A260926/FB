// connect_race_example.cpp
//
// Usage example for the opt-in interleaved connection race added to
// cpp-httplib's Client. By default the Client keeps the original serial
// address walk (try each resolved address in order until one connects).
// Calling set_interleaved_connect(true) switches on the staggered race:
//
//   * resolved addresses keep their order inside each address family;
//   * scheduling alternates IPv6 and IPv4 starting with the first candidate's
//     family (so a slow route on one family cannot block the other);
//   * the first candidate connects immediately, and while it is still waiting
//     the next candidate is started every `stagger` (default 250ms);
//   * at most two sockets are waiting at the same time;
//   * a candidate that fails immediately frees its slot and the next candidate
//     starts without waiting another interval;
//   * all attempts share one connection_timeout measured from when resolution
//     results become available;
//   * writable sockets are checked with SO_ERROR and only the first real
//     success is used; every other socket (including other same-round
//     successes) is closed.
//
// Build from the repository root:
//   c++ -std=c++17 -O2 -pthread -I. \
//       examples/connect_race_example.cpp -o connect_race_example
//
// The example starts a local plain-HTTP server (no TLS, no external DNS) and
// asks the race-enabled client to fetch a body from it.

#include "httplib.h"

#include <chrono>
#include <iostream>
#include <thread>

int main() {
  httplib::Server server;
  server.Get("/hello",
             [](const httplib::Request &, httplib::Response &res) {
               res.set_content("hello via the interleaved connect race\n",
                               "text/plain");
             });

  const int port = server.bind_to_any_port("127.0.0.1");
  if (port <= 0) {
    std::cerr << "failed to bind the example server\n";
    return 1;
  }

  std::thread server_thread([&] { server.listen_after_bind(); });
  server.wait_until_ready();

  httplib::Client client("127.0.0.1", port);

  // Opt in; the second argument is the configurable stagger interval. The
  // default when omitted is std::chrono::milliseconds(250).
  client.set_interleaved_connect(true, std::chrono::milliseconds(250));
  // The single shared budget for the whole race round (plus normal I/O timeouts).
  client.set_connection_timeout(std::chrono::seconds(3));
  client.set_read_timeout(std::chrono::seconds(3));
  client.set_write_timeout(std::chrono::seconds(3));
  client.set_keep_alive(true);

  const auto result = client.Get("/hello");
  if (result) {
    std::cout << "GET /hello -> " << result->status << '\n'
              << result->body;
  } else {
    std::cerr << "GET /hello failed: " << httplib::to_string(result.error())
              << '\n';
  }

  // A second request reuses the established keep-alive connection; no
  // resolution or racing happens for the reused socket.
  const auto again = client.Get("/hello");
  if (again) {
    std::cout << "GET /hello (keep-alive) -> " << again->status << '\n';
  }

  client.stop();
  server.stop();
  server_thread.join();

  return result && again ? 0 : 1;
}
