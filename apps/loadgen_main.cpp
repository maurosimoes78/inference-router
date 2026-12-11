// Load generator: sends a mix of simple and demanding prompts through the
// router so the dashboard has something to show.
#include <algorithm>
#include <atomic>
#include <iostream>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <httplib.h>

#include <nlohmann/json.hpp>

#include "cli_main.hpp"
#include "ir/upstream/httplib_upstream.hpp"
#include "ir/config/config.hpp"
#include "ir/server/api_paths.hpp"
#include "ir/server/server_defaults.hpp"
#include "ir/upstream/openai_protocol.hpp"

namespace {

using nlohmann::json;

constexpr int kMaxConcurrency = 256;
constexpr std::string_view kErrorKey = R"("error":)";

std::string default_router_url() {
  return "http://" + std::string(ir::kDefaultListenHost) + ":" + std::to_string(ir::kDefaultListenPort);
}

const std::string kChatPath(ir::upstream_path(ir::ApiKind::ChatCompletions));

const char* kUsage = R"(usage: ir-loadgen [options]
  --url <url>          router base URL (default: the router's default address)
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

int run(const CliArgs& args) {
  // Validated here, with a message, rather than failing inside a worker thread.
  const ir::Backend router{"router", ir::Tier::Light,
                           ir::normalize_base_url(args.get("url", default_router_url()), "--url"),
                           ""};
  const int total = args.get_int("requests", 40);
  const int concurrency = args.get_int("concurrency", 4);
  const double stream_ratio = args.get_double("stream-ratio", 0.5);
  if (total < 0) throw std::invalid_argument("--requests must not be negative");
  if (concurrency < 1 || concurrency > kMaxConcurrency) {
    throw std::invalid_argument("--concurrency must be within 1.." + std::to_string(kMaxConcurrency));
  }
  if (!(stream_ratio >= 0.0 && stream_ratio <= 1.0)) {
    throw std::invalid_argument("--stream-ratio must be within 0..1");
  }
  const auto seed = static_cast<unsigned>(args.get_int("seed", 7));


  std::atomic<int> next{0};
  std::atomic<int> failures{0};
  std::vector<std::jthread> clients;  // joined on every path, exceptions included
  for (int c = 0; c < concurrency; ++c) {
    const auto work = [&, c] {
      std::mt19937 rng(seed + static_cast<unsigned>(c));
      std::bernoulli_distribution streamed(stream_ratio);
      ir::HttplibUpstream client;
      while (next.fetch_add(1) < total) {
        const bool stream = streamed(rng);
        const auto body = make_body(rng, stream).dump();
        // A failed stream still answers 200 and ends with an error event.
        // The key may straddle two network reads, so the end of the previous
        // read is searched together with the next one.
        bool stream_error = false;
        std::string tail;
        const auto response =
            stream ? client.post_stream(router, kChatPath, body,
                                        [&stream_error, &tail](std::string_view chunk) {
                                          tail.append(chunk);
                                          stream_error = stream_error ||
                                                         tail.find(kErrorKey) != std::string::npos;
                                          tail.erase(0, tail.size() - std::min(tail.size(), kErrorKey.size()));
                                          return true;
                                        })
                   : client.post(router, kChatPath, body);
        if (!response.ok() || stream_error) ++failures;
      }
    };
    // An exception must not escape a thread (std::terminate): count it instead.
    clients.emplace_back([work, &failures] {
      try {
        work();
      } catch (const std::exception&) {
        ++failures;
      }
    });
  }
  for (auto& client : clients) client.join();

  httplib::Client http(router.base_url);
  const auto metrics = http.Get(std::string(ir::kApiMetricsPath));
  std::cout << "sent " << total << " requests, " << failures.load() << " failed\n";
  if (metrics && metrics->status == 200) {
    const auto snapshot = json::parse(metrics->body);
    std::cout << "routes by tier: " << snapshot["routes_by_tier"].dump() << '\n'
              << "latency p50/p95: " << snapshot["latency_p50_ms"].get<double>() << " / "
              << snapshot["latency_p95_ms"].get<double>() << " ms\n"
              << "mean tokens/s:   " << snapshot["tokens_per_second_avg"].get<double>() << '\n';
  }
  return failures.load() == 0 ? 0 : 2;
}

}  // namespace

int main(int argc, char** argv) { return run_cli(argc, argv, kUsage, run); }
