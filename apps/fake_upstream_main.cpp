// Fake OpenAI-compatible server for demos: no model, no GPU required.
#include <chrono>
#include <iostream>
#include <string>

#include "cli_main.hpp"
#include "shutdown_signal.hpp"
#include "ir/fake/fake_upstream_server.hpp"

namespace {

constexpr int kDefaultPort = 9001;

std::string usage() {
  const ir::FakeUpstreamServer::Options defaults;
  return "usage: fake-upstream [options]\n"
         "  --host <address>   listen address (default " + defaults.host + ")\n"
         "  --port <port>      listen port (default " + std::to_string(kDefaultPort) + ")\n"
         "  --model <id>       model id reported to clients (default " + defaults.model + ")\n"
         "  --tps <n>          generated tokens per second (default " +
         std::to_string(static_cast<int>(defaults.tokens_per_second)) + ")\n"
         "  --ttft-ms <n>      delay before the first token (default " +
         std::to_string(defaults.first_token_delay.count()) + ")\n";
}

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

int main(int argc, char** argv) { return run_cli(argc, argv, usage(), run); }
