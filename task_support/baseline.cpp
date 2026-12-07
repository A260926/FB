#include "httplib.h"
#include <atomic>
#include <iostream>
#include <stdexcept>
#include <thread>
static void require(bool value, const char *message) {
  if (!value) throw std::runtime_error(message);
}
struct RunningServer {
  httplib::Server server;
  std::thread worker;
  int port;
  RunningServer() {
    server.Get(R"(.*)", [](const httplib::Request &, httplib::Response &res) {
      std::string bytes;
      for (int i=0;i<64;++i) bytes.push_back(static_cast<char>(i));
      res.set_content(bytes,"application/octet-stream");
    });
    port=server.bind_to_any_port("127.0.0.1");
    require(port>0,"bind");
    worker=std::thread([this]{server.listen_after_bind();});
    server.wait_until_ready();
  }
  ~RunningServer(){server.stop(); if(worker.joinable()) worker.join();}
};
int main() {
  try {
    RunningServer fixture;
    std::atomic<int> opened{0};
    httplib::Client cli("asset.internal",fixture.port);
    cli.set_direct_hostname_addr_map({{"asset.internal","127.0.0.1"}});
    cli.set_address_family(AF_INET);
    cli.set_interface("127.0.0.1");
    cli.set_connection_timeout(2);
    cli.set_read_timeout(2);
    cli.set_write_timeout(2);
    cli.set_keep_alive(true);
    cli.set_socket_options([&](socket_t){++opened;});
    int sum=0;
    for(int call=0;call<2;++call) {
      auto result=cli.Get("/bytes");
      require(bool(result),"GET transport");
      require(result->status==200,"GET status");
      require(result->body.size()==64,"GET length");
      int actual=0; for(unsigned char c:result->body) actual+=c;
      require(actual==2016,"GET checksum"); sum=actual;
    }
    require(opened==1,"keep-alive reused");
    cli.stop();
    httplib::Client proxied("origin.internal",80);
    proxied.set_proxy("127.0.0.1",fixture.port);
    auto via=proxied.Get("/bytes");
    require(via && via->status==200 && via->body.size()==64,"proxy response");
    require(via->body[63]==63,"proxy bytes");
    std::cout<<"BASELINE_HTTP bytes=64 sum="<<sum<<" reused=1 proxy_status="<<via->status<<"\n";
    return 0;
  } catch(const std::exception &e) {
    std::cerr<<"BASELINE_FAIL "<<e.what()<<"\n"; return 1;
  }
}
