#include <gtest/gtest.h>

#include <nlohmann/json.hpp>

#include "ir/complexity/length_estimator.hpp"
#include "ir/config/config.hpp"
#include "ir/metrics/rolling_metrics.hpp"
#include "ir/server/inference_service.hpp"

namespace ir {
namespace {

using nlohmann::json;

// In-memory upstream that remembers what it received.
class ScriptedUpstream final : public UpstreamClient {
 public:
  UpstreamResponse response{200, R"({"choices":[{"message":{"content":"ok"}}],"usage":{"completion_tokens":7}})",
                            "application/json"};
  std::vector<std::string> chunks{"data: {\"choices\":[{\"delta\":{\"content\":\"a\"}}]}\n\n",
                                  "data: {\"choices\":[{\"delta\":{\"content\":\"b\"}}]}\n\n",
                                  "data: [DONE]\n\n"};
  int stream_status = 200;

  Backend last_backend;
  std::string last_path;
  json last_body;

  UpstreamResponse post(const Backend& backend, const std::string& path,
                        const std::string& body) override {
    remember(backend, path, body);
    return response;
  }

  int post_stream(const Backend& backend, const std::string& path, const std::string& body,
                  const ChunkSink& sink) override {
    remember(backend, path, body);
    for (const auto& chunk : chunks) {
      if (!sink(chunk)) break;
    }
    return stream_status;
  }

 private:
  void remember(const Backend& backend, const std::string& path, const std::string& body) {
    last_backend = backend;
    last_path = path;
    last_body = json::parse(body);
  }
};

class InferenceServiceTest : public ::testing::Test {
 protected:
  void SetUp() override {
    auto registry = std::make_shared<const BackendRegistry>(std::vector<Backend>{
        {"small", Tier::Light, "http://127.0.0.1:1", "small-model"},
        {"big", Tier::Heavy, "http://127.0.0.1:2", "big-model"}});
    auto router = std::make_shared<const Router>(std::make_shared<LengthEstimator>(20),
                                                 build_policy_chain({}, registry), registry);
    hub->subscribe(metrics);
    service = std::make_shared<InferenceService>(router, upstream, hub);
  }

  static json chat(const std::string& text, bool stream = false) {
    return {{"model", "auto"}, {"stream", stream}, {"messages", {{{"role", "user"}, {"content", text}}}}};
  }

  std::shared_ptr<ScriptedUpstream> upstream = std::make_shared<ScriptedUpstream>();
  std::shared_ptr<MetricsHub> hub = std::make_shared<MetricsHub>();
  std::shared_ptr<RollingMetrics> metrics = std::make_shared<RollingMetrics>();
  std::shared_ptr<InferenceService> service;
};

TEST_F(InferenceServiceTest, RoutesAndRewritesModel) {
  const auto prepared = service->prepare(chat("a prompt that is long enough"), ApiKind::ChatCompletions);
  EXPECT_EQ(prepared.route.backend.name, "big");
  EXPECT_EQ(json::parse(prepared.upstream_body)["model"], "big-model");

  const auto response = service->execute(prepared);
  EXPECT_EQ(response.status, 200);
  EXPECT_EQ(upstream->last_path, "/v1/chat/completions");
  EXPECT_EQ(upstream->last_backend.name, "big");
  EXPECT_FALSE(upstream->last_body.contains("stream_options"));
}

TEST_F(InferenceServiceTest, PublishesRecordForBufferedRequest) {
  (void)service->execute(service->prepare(chat("hi"), ApiKind::ChatCompletions));
  const auto snapshot = metrics->snapshot();
  ASSERT_EQ(snapshot.recent_requests.size(), 1U);
  const auto& point = snapshot.recent_requests[0];
  EXPECT_EQ(point.backend, "small");
  EXPECT_EQ(point.completion_tokens, 7U);
  EXPECT_FALSE(point.streamed);
  EXPECT_TRUE(point.ok);
}

TEST_F(InferenceServiceTest, RelaysStreamAndMeasuresTokens) {
  const auto prepared = service->prepare(chat("hi", true), ApiKind::ChatCompletions);
  EXPECT_TRUE(upstream->last_body.is_null());  // nothing sent during prepare

  std::string relayed;
  const int status = service->execute_stream(prepared, [&](std::string_view chunk) {
    relayed += chunk;
    return true;
  });
  EXPECT_EQ(status, 200);
  EXPECT_EQ(upstream->last_body["stream_options"]["include_usage"], true);
  EXPECT_NE(relayed.find("[DONE]"), std::string::npos);

  const auto point = metrics->snapshot().recent_requests.at(0);
  EXPECT_TRUE(point.streamed);
  EXPECT_EQ(point.completion_tokens, 2U);
}

TEST_F(InferenceServiceTest, StopsRelayWhenClientGoesAway) {
  const auto prepared = service->prepare(chat("hi", true), ApiKind::ChatCompletions);
  int delivered = 0;
  service->execute_stream(prepared, [&](std::string_view) { return ++delivered < 1; });
  EXPECT_EQ(delivered, 1);
}

TEST_F(InferenceServiceTest, RecordsUnreachableBackendAsError) {
  upstream->response = {0, "connection refused", "text/plain"};
  const auto response = service->execute(service->prepare(chat("hi"), ApiKind::ChatCompletions));
  EXPECT_EQ(response.status, 0);
  EXPECT_EQ(metrics->snapshot().errors_total, 1U);
}

TEST_F(InferenceServiceTest, UsesCompletionsPath) {
  (void)service->execute(service->prepare(json{{"prompt", "hi"}}, ApiKind::Completions));
  EXPECT_EQ(upstream->last_path, "/v1/completions");
}

TEST_F(InferenceServiceTest, RejectsInvalidRequests) {
  EXPECT_THROW((void)service->prepare(json{{"messages", "nope"}}, ApiKind::ChatCompletions),
               std::invalid_argument);
}

}  // namespace
}  // namespace ir
