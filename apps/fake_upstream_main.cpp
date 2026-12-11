// Fake OpenAI-compatible server for demos: no model, no GPU required.
#include <chrono>
#include <iostream>

#include "cli_main.hpp"
#include "shutdown_signal.hpp"
#include "ir/fake/fake_upstream_server.hpp"

namespace {

constexpr int kDefaultPort = 9001;

const char* kUsage = R"(usage: fake-upstream [options]
  --host <address>   listen address (default 127.0.0.1)
  --port <port>      listen port (default 9001)
  --model <id>       model id reported to clients
  --tps <n>          generated tokens per second (default 60)
  --ttft-ms <n>      delay before the first token (default 50)
)";

int run(const CliArgs& args) {
  ir::FakeUpstreamServer::Options options;
  options.port = kDefaultPort;
  options.host = args.get("host", options.host);
  options.port = args.get_int("port", options.port);
  options.model = args.get("model", options.model);
  options.tokens_per_second = args.get_double("tps", options.tokens_per_second);
  options.first_token_delay = std::chrono::milliseconds(
      args.get_int("ttft-ms", static_cast<int>(options.first_token_delay.count())));

  ir::FakeUpstreamServer server(options);
  server.start();
  std::cout << "fake-upstream '" << options.model << "' on " << server.base_url() << " ("
            << options.tokens_per_second << " tok/s)\n";

  wait_for_shutdown_signal();
  server.stop();
  return 0;
}

}  // namespace

int main(int argc, char** argv) { return run_cli(argc, argv, kUsage, run); }
