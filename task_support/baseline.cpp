#include "httplib.h"
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

void check(bool ok, const char* what) {
 if (!ok) { std::cerr << "baseline failed: " << what << '\n'; std::exit(1); }
}
int main() {
 httplib::Server server;
 std::string first, last;
 server.Post("/start", [&](const httplib::Request& req, httplib::Response& res) {
  first = req.body;
  res.set_redirect("/last",307);
 });
 server.Post("/last", [&](const httplib::Request& req, httplib::Response& res) {
  last = req.body;
  res.set_content("received","text/plain");
 });
 server.set_expect_100_continue_handler([](const httplib::Request& req, httplib::Response&) {
  return req.path == "/reject" ? 417 : 100;
 });
 server.Post("/reject",[](const httplib::Request&,httplib::Response& res) { res.status=500; });
 auto port=server.bind_to_any_port("127.0.0.1");
 check(port>0,"bind");
 std::thread worker([&]{ server.listen_after_bind(); });
 server.wait_until_ready();
 httplib::Client client("127.0.0.1",port);
 client.set_follow_location(true);
 std::string body(17000,'x'); body[4095]='Q'; body.back()='Z';
 std::atomic<int> starts{0};
 httplib::ContentProvider provider=[&](size_t offset,size_t length,httplib::DataSink& sink) {
  if(offset==0) ++starts;
  size_t n=(std::min)(size_t(1024),(std::min)(length,body.size()-offset));
  return sink.write(body.data()+offset,n);
 };
 auto result=client.Post("/start",body.size(),provider,"application/octet-stream");
 check(result && result->status==200 && result->body=="received","redirect result");
 check(first==body && last==body,"wire body across 307");
 check(starts==2,"existing provider restarts on redirect");
 std::cout << "BASELINE_307_PROVIDER_STARTS=2\n";
 starts=0;
 auto rejected=client.Post("/reject",httplib::Headers{{"Expect","100-continue"}},body.size(),provider,"application/octet-stream");
 check(rejected && rejected->status==417,"expect early final");
 check(starts==0,"expect must not consume rejected body");
 std::cout << "BASELINE_EXPECT_PROVIDER_STARTS=0\n";
 server.stop(); worker.join();
 std::cout << "BASELINE_HTTP_OK\n";
}
