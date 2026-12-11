// End-to-end: real HTTP between a client, the router and two fake upstreams.
#include <gtest/gtest.h>

#include <thread>

#include <httplib.h>

#include <nlohmann/json.hpp>

#include "ir/complexity/heuristic_estimator.hpp"
#include "ir/config/config.hpp"
#include "ir/routing/policy_chain_factory.hpp"
#include "ir/fake/fake_upstream_server.hpp"
#include "ir/metrics/rolling_metrics.hpp"
#include "ir/server/proxy_server.hpp"
#include "ir/upstream/httplib_upstream.hpp"
#include "test_support.hpp"

namespace ir {
namespace {

using nlohmann::json;

FakeUpstreamServer::Options fake(const std::string& model) {
  FakeUpstreamServer::Options options;
  options.model = model;
  options.tokens_per_second = 4000.0;
  options.first_token_delay = std::chrono::milliseconds(5);
  return options;
}

class RouterEndToEnd : public ::testing::Test {
 protected:
  void SetUp() override {
    light.start();
    heavy.start();

    registry = std::make_shared<const BackendRegistry>(std::vector<Backend>{
        {"light", Tier::Light, light.base_url(), "light-model"},
        {"heavy", Tier::Heavy, heavy.base_url(), "heavy-model"},
        {"dead", Tier::Heavy, "http://127.0.0.1:1", "dead-model"}});
    auto hub = std::make_shared<MetricsHub>();
    hub->subscribe(metrics);
    auto router = std::make_shared<const Router>(std::make_shared<HeuristicEstimator>(),
                                                 build_policy_chain({}, registry), registry);
    auto service = std::make_shared<InferenceService>(
        router,
        std::make_shared<HttplibUpstream>(HttplibUpstream::Timeouts{std::chrono::milliseconds(500),
                                                                    std::chrono::seconds(10)}),
        hub);
    proxy = std::make_unique<ProxyServer>(
        ServerOptions{"127.0.0.1", 0, "", std::chrono::milliseconds(50)}, service, metrics, registry);
    proxy->start();
    client = std::make_unique<httplib::Client>("127.0.0.1", proxy->port());
    client->set_read_timeout(std::chrono::seconds(10));
  }

  void TearDown() override {
    proxy->stop();
    heavy.stop();
    light.stop();
  }

  static std::string chat(const std::string& text, bool stream = false, int max_tokens = 8,
                          const std::string& model = "auto") {
    return test::chat_body(text, stream, max_tokens, model).dump();
  }

  httplib::Result post(const std::string& body, const char* path = "/v1/chat/completions") {
    return client->Post(path, body, "application/json");
  }

  FakeUpstreamServer light{fake("light-model")};
  FakeUpstreamServer heavy{fake("heavy-model")};
  std::shared_ptr<const BackendRegistry> registry;
  std::shared_ptr<RollingMetrics> metrics = std::make_shared<RollingMetrics>();
  std::unique_ptr<ProxyServer> proxy;
  std::unique_ptr<httplib::Client> client;
};

TEST_F(RouterEndToEnd, SimplePromptGoesToLightBackend) {
  const auto res = post(chat("Hi!"));
  ASSERT_TRUE(res);
  EXPECT_EQ(res->status, 200);
  EXPECT_EQ(res->get_header_value("X-Router-Backend"), "light");
  EXPECT_EQ(res->get_header_value("X-Router-Tier"), "light");
  const auto body = json::parse(res->body);
  EXPECT_EQ(body["model"], "light-model");
  EXPECT_EQ(body["usage"]["completion_tokens"], 8);
  EXPECT_EQ(light.requests_served(), 1U);
  EXPECT_EQ(heavy.requests_served(), 0U);
}

TEST_F(RouterEndToEnd, ComplexPromptGoesToHeavyBackend) {
  const auto prompt =
      "Explain step by step why this algorithm is slow, analyze its complexity and refactor it:\n"
      "```cpp\nfor (int i = 0; i < n; ++i) { for (int j = 0; j < n; ++j) { f(i, j); } }\n```";
  const auto res = post(chat(prompt));
  ASSERT_TRUE(res);
  EXPECT_EQ(res->status, 200);
  EXPECT_EQ(res->get_header_value("X-Router-Backend"), "heavy");
  EXPECT_EQ(json::parse(res->body)["model"], "heavy-model");
}

TEST_F(RouterEndToEnd, StreamsServerSentEventsAndMeasuresThem) {
  const auto res = post(chat("Hi!", true, 12));
  ASSERT_TRUE(res);
  EXPECT_EQ(res->status, 200);
  EXPECT_NE(res->get_header_value("Content-Type").find("text/event-stream"), std::string::npos);
  EXPECT_NE(res->body.find("data: [DONE]"), std::string::npos);

  const auto snapshot = metrics->snapshot();
  ASSERT_EQ(snapshot.recent_requests.size(), 1U);
  const auto& point = snapshot.recent_requests[0];
  EXPECT_TRUE(point.streamed);
  EXPECT_EQ(point.completion_tokens, 12U);  // the fake sends one token per delta
  EXPECT_GT(point.tokens_per_second, 0.0);
  EXPECT_GT(point.time_to_first_token_ms, 0.0);
  EXPECT_LE(point.time_to_first_token_ms, point.latency_ms);
}

TEST_F(RouterEndToEnd, LegacyCompletionsEndpoint) {
  const auto res =
      post(R"({"prompt":"Once upon a time","max_tokens":4})", "/v1/completions");
  ASSERT_TRUE(res);
  EXPECT_EQ(res->status, 200);
  EXPECT_EQ(json::parse(res->body)["object"], "text_completion");
}

TEST_F(RouterEndToEnd, PinnedModelBypassesHeuristic) {
  const auto res = post(chat("Hi!", false, 4, "heavy"));
  ASSERT_TRUE(res);
  EXPECT_EQ(res->get_header_value("X-Router-Backend"), "heavy");
  EXPECT_EQ(res->get_header_value("X-Router-Reason"), "pinned");
}

TEST_F(RouterEndToEnd, UnreachableBackendIsBadGateway) {
  const auto res = post(chat("Hi!", false, 4, "dead"));
  ASSERT_TRUE(res);
  EXPECT_EQ(res->status, 502);
  EXPECT_EQ(json::parse(res->body)["error"]["type"], "upstream_error");
  EXPECT_EQ(metrics->snapshot().errors_total, 1U);
}

TEST_F(RouterEndToEnd, UnreachableBackendInStreamEmitsErrorEvent) {
  const auto res = post(chat("Hi!", true, 4, "dead"));
  ASSERT_TRUE(res);
  EXPECT_EQ(res->status, 200);  // headers precede the upstream call; the failure is an event
  EXPECT_NE(res->body.find("upstream_error"), std::string::npos);
}

TEST_F(RouterEndToEnd, StopEndsOpenStreamsCleanly) {
  httplib::Result streamed;
  std::thread client_thread([&] { streamed = post(chat("Hi!", true, 4096)); });
  // Wait (without a deadline that a slow machine could miss) for the stream
  // to reach the backend, then stop the router while it runs.
  while (light.requests_served() == 0) std::this_thread::sleep_for(std::chrono::milliseconds(5));
  proxy->stop();
  client_thread.join();
  ASSERT_TRUE(streamed);
  const bool finished = streamed->body.find("data: [DONE]") != std::string::npos;
  const bool cancelled = streamed->body.find("router is shutting down") != std::string::npos;
  EXPECT_TRUE(finished || cancelled) << streamed->body.substr(0, 200);
  EXPECT_EQ(metrics->snapshot().requests_total, 1U);  // recorded either way
}

TEST_F(RouterEndToEnd, InvalidJsonIsBadRequest) {
  const auto res = post("{not json");
  ASSERT_TRUE(res);
  EXPECT_EQ(res->status, 400);
  const auto wrong_type = post(R"({"messages":[{"role":"user","content":5}]})");
  ASSERT_TRUE(wrong_type);
  EXPECT_EQ(wrong_type->status, 200);  // non-text content is ignored, not fatal
  const auto null_stream = post(R"({"messages":[{"role":"user","content":"x"}],"stream":null})");
  ASSERT_TRUE(null_stream);
  EXPECT_EQ(null_stream->status, 200);
  const auto deep = post(R"({"messages":[{"role":"user","content":"x"}],"pad":)" +
                         std::string(100000, '[') + std::string(100000, ']') + "}");
  ASSERT_TRUE(deep);
  EXPECT_EQ(deep->status, 400);
  const auto missing = post("{}");
  ASSERT_TRUE(missing);
  EXPECT_EQ(missing->status, 400);
}

TEST_F(RouterEndToEnd, ExposesModelsHealthAndBackends) {
  const auto models = client->Get("/v1/models");
  ASSERT_TRUE(models);
  const auto data = json::parse(models->body)["data"];
  ASSERT_EQ(data.size(), 4U);
  EXPECT_EQ(data[0]["id"], "auto");

  const auto health = client->Get("/healthz");
  ASSERT_TRUE(health);
  EXPECT_EQ(health->status, 200);

  const auto backends = client->Get("/api/backends");
  ASSERT_TRUE(backends);
  EXPECT_EQ(json::parse(backends->body).size(), 3U);
}

TEST_F(RouterEndToEnd, ExposesPrometheusAndJsonMetrics) {
  ASSERT_TRUE(post(chat("Hi!")));

  const auto prometheus = client->Get("/metrics");
  ASSERT_TRUE(prometheus);
  EXPECT_NE(prometheus->body.find(R"(ir_requests_total{backend="light",tier="light"} 1)"),
            std::string::npos);

  const auto snapshot = client->Get("/api/metrics");
  ASSERT_TRUE(snapshot);
  EXPECT_EQ(json::parse(snapshot->body)["requests_total"], 1);
  EXPECT_EQ(snapshot->get_header_value("Access-Control-Allow-Origin"), "*");
}

TEST_F(RouterEndToEnd, EventStreamPushesSnapshots) {
  std::string received;
  const auto res = client->Get("/api/events", [&](const char* data, std::size_t length) {
    received.append(data, length);
    return received.find("\n\n") == std::string::npos;  // stop after the first event
  });
  EXPECT_NE(received.find("event: metrics"), std::string::npos);
  const auto start = received.find("data: ") + 6;
  const auto payload = json::parse(received.substr(start, received.find("\n\n") - start));
  EXPECT_TRUE(payload.contains("requests_total"));
}

}  // namespace
}  // namespace ir
