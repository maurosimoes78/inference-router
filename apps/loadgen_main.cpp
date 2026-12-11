// Load generator: sends a mix of simple and demanding prompts through the
// router so the dashboard has something to show.
#include <atomic>
#include <iostream>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <httplib.h>

#include <nlohmann/json.hpp>

#include "cli_args.hpp"
#include "ir/upstream/upstream_client.hpp"

namespace {

using nlohmann::json;

const char* kUsage = R"(usage: ir-loadgen [options]
  --url <url>          router base URL (default http://127.0.0.1:8080)
  --requests <n>       total requests (default 40)
  --concurrency <n>    parallel clients (default 4)
  --stream-ratio <r>   fraction of streamed requests, 0..1 (default 0.5)
  --seed <n>           random seed (default 7)
)";

const std::vector<std::string> kSimplePrompts = {
    "Hi!",
    "What is the capital of France?",
    "Translate 'good morning' to Spanish.",
    "Give me a synonym for happy.",
    "What time zone is Lisbon in?",
};

const std::vector<std::string> kComplexPrompts = {
    "Explain step by step why quicksort has O(n log n) average complexity, compare it with "
    "mergesort and analyze the trade-offs for cache behaviour on modern CPUs.",
    "Design a rate limiter for a distributed API gateway. Explain the algorithm, the data "
    "structures, the failure modes and how you would test it.",
    "Refactor this code and explain why:\n```cpp\nint f(int* a,int n){int s=0;for(int i=0;i<n;i++)"
    "{if(a[i]%2==0){s+=a[i];}else{s-=a[i];}}return s;}\n```",
    "Derive the backpropagation equations for a two-layer network and prove that the gradient "
    "of the softmax cross-entropy loss is p - y.",
};

json make_body(std::mt19937& rng, bool stream) {
  std::bernoulli_distribution complex(0.4);
  const auto& pool = complex(rng) ? kComplexPrompts : kSimplePrompts;
  std::uniform_int_distribution<std::size_t> pick(0, pool.size() - 1);
  std::uniform_int_distribution<int> tokens(16, 160);
  return {{"model", "auto"},
          {"stream", stream},
          {"max_tokens", tokens(rng)},
          {"messages", json::array({{{"role", "user"}, {"content", pool[pick(rng)]}}})}};
}

}  // namespace

int main(int argc, char** argv) {
  try {
    const CliArgs args(argc, argv);
    if (args.has("help")) {
      std::cout << kUsage;
      return 0;
    }
    const ir::Backend router{"router", ir::Tier::Light, args.get("url", "http://127.0.0.1:8080"), ""};
    const int total = args.get_int("requests", 40);
    const int concurrency = std::max(1, args.get_int("concurrency", 4));
    const double stream_ratio = args.get_double("stream-ratio", 0.5);
    const auto seed = static_cast<unsigned>(args.get_int("seed", 7));

    std::atomic<int> next{0};
    std::atomic<int> failures{0};
    std::vector<std::thread> clients;
    for (int c = 0; c < concurrency; ++c) {
      clients.emplace_back([&, c] {
        std::mt19937 rng(seed + static_cast<unsigned>(c));
        std::bernoulli_distribution streamed(stream_ratio);
        ir::HttplibUpstream client;
        while (next.fetch_add(1) < total) {
          const bool stream = streamed(rng);
          const auto body = make_body(rng, stream).dump();
          const int status =
              stream ? client.post_stream(router, "/v1/chat/completions", body,
                                          [](std::string_view) { return true; })
                     : client.post(router, "/v1/chat/completions", body).status;
          if (status < 200 || status >= 300) ++failures;
        }
      });
    }
    for (auto& client : clients) client.join();

    httplib::Client http(router.base_url);
    const auto metrics = http.Get("/api/metrics");
    std::cout << "sent " << total << " requests, " << failures.load() << " failed\n";
    if (metrics && metrics->status == 200) {
      const auto snapshot = json::parse(metrics->body);
      std::cout << "routes by tier: " << snapshot["routes_by_tier"].dump() << '\n'
                << "latency p50/p95: " << snapshot["latency_p50_ms"].get<double>() << " / "
                << snapshot["latency_p95_ms"].get<double>() << " ms\n"
                << "mean tokens/s:   " << snapshot["tokens_per_second_avg"].get<double>() << '\n';
    }
    return failures.load() == 0 ? 0 : 2;
  } catch (const std::exception& error) {
    std::cerr << "error: " << error.what() << '\n' << kUsage;
    return 1;
  }
}
