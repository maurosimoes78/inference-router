// Fake OpenAI-compatible server for demos: no model, no GPU required.
#include <chrono>
#include <iostream>

#include "cli_args.hpp"
#include "shutdown_signal.hpp"
#include "ir/fake/fake_upstream_server.hpp"

namespace {

const char* kUsage = R"(usage: fake-upstream [options]
  --host <address>   listen address (default 127.0.0.1)
  --port <port>      listen port (default 9001)
  --model <id>       model id reported to clients
  --tps <n>          generated tokens per second (default 60)
  --ttft-ms <n>      delay before the first token (default 50)
)";

}  // namespace

int main(int argc, char** argv) {
  try {
    const CliArgs args(argc, argv);
    if (args.has("help")) {
      std::cout << kUsage;
      return 0;
    }
    ir::FakeUpstreamServer::Options options;
    options.host = args.get("host", "127.0.0.1");
    options.port = args.get_int("port", 9001);
    options.model = args.get("model", "fake-model");
    options.tokens_per_second = args.get_double("tps", 60.0);
    options.first_token_delay = std::chrono::milliseconds(args.get_int("ttft-ms", 50));

    ir::FakeUpstreamServer server(options);
    server.start();
    std::cout << "fake-upstream '" << options.model << "' on " << server.base_url() << " ("
              << options.tokens_per_second << " tok/s)\n";

    wait_for_shutdown_signal();
    server.stop();
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "error: " << error.what() << '\n' << kUsage;
    return 1;
  }
}
