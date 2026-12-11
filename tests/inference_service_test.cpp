#include <gtest/gtest.h>

#include <nlohmann/json.hpp>

#include "ir/complexity/length_estimator.hpp"
#include "ir/config/config.hpp"
#include "ir/routing/policy_chain_factory.hpp"
#include "ir/metrics/rolling_metrics.hpp"
#include "ir/server/inference_service.hpp"
#include "test_support.hpp"

namespace ir {
namespace {

using nlohmann::json;

// In-memory upstream that remembers what it received.
class ScriptedUpstream final : public UpstreamClient {
 public:
  UpstreamResponse response{200, R"({"choices":[{"message":{"content":"ok"}}],"usage":{"completion_tokens":7}})",
                            "application/json"};
  std::vector<std::string> chunks{test::content_delta("a"), test::content_delta("b"),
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

  UpstreamResponse post_stream(const Backend& backend, const std::string& path,
                               const std::string& body, const ChunkSink& sink) override {
    remember(backend, path, body);
    if (stream_status < 200 || stream_status >= 300) return {stream_status, "overloaded", "text/plain"};
    for (const auto& chunk : chunks) {
      if (!sink(chunk)) break;
    }
    return {stream_status, "", "text/event-stream"};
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
    auto registry = test::two_tiers();
    auto router = std::make_shared<const Router>(std::make_shared<LengthEstimator>(20),
                                                 build_policy_chain({}, registry), registry);
    hub->subscribe(metrics);
    service = std::make_shared<InferenceService>(router, upstream, hub);
  }

  // Streams a short prompt, discarding what is relayed.
  UpstreamResponse run_stream() {
    return service->execute_stream(service->prepare(chat("hi", true), ApiKind::ChatCompletions),
                                   [](std::string_view) { return true; });
  }

  static json chat(const std::string& text, bool stream = false) {
    return test::chat_body(text, stream);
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
  const auto response = service->execute_stream(prepared, [&](std::string_view chunk) {
    relayed += chunk;
    return true;
  });
  EXPECT_EQ(response.status, 200);
  EXPECT_FALSE(upstream->last_body.contains("stream_options"));  // forwarded untouched
  EXPECT_NE(relayed.find("[DONE]"), std::string::npos);

  const auto point = metrics->snapshot().recent_requests.at(0);
  EXPECT_TRUE(point.streamed);
  EXPECT_EQ(point.completion_tokens, 2U);
}

TEST_F(InferenceServiceTest, StopsRelayWhenClientGoesAway) {
  const auto prepared = service->prepare(chat("hi", true), ApiKind::ChatCompletions);
  int delivered = 0;
  (void)service->execute_stream(prepared, [&](std::string_view) { return ++delivered < 1; });
  EXPECT_EQ(delivered, 1);
}

TEST_F(InferenceServiceTest, DoesNotRelayFailedStreamBody) {
  upstream->stream_status = 503;
  std::string relayed;
  const auto response = service->execute_stream(
      service->prepare(chat("hi", true), ApiKind::ChatCompletions), [&](std::string_view chunk) {
        relayed += chunk;
        return true;
      });
  EXPECT_EQ(response.status, 503);
  EXPECT_EQ(response.body, "overloaded");
  EXPECT_TRUE(relayed.empty());
  EXPECT_EQ(metrics->snapshot().errors_total, 1U);
}

TEST_F(InferenceServiceTest, LeavesFirstTokenTimeEmptyWithoutOutput) {
  upstream->chunks = {"data: [DONE]\n\n"};
  run_stream();
  const auto snapshot = metrics->snapshot();
  EXPECT_DOUBLE_EQ(snapshot.recent_requests.at(0).time_to_first_token_ms, 0.0);
  EXPECT_DOUBLE_EQ(snapshot.time_to_first_token_p50_ms, 0.0);
}

TEST_F(InferenceServiceTest, StreamCutByShutdownIsRecordedAsRouterStopping) {
  const auto response = service->execute_stream(
      service->prepare(chat("hi", true), ApiKind::ChatCompletions),
      [](std::string_view) { return true; }, [] { return true; });
  EXPECT_EQ(response.status, kRouterStopping);
  EXPECT_EQ(metrics->snapshot().recent_requests.at(0).ok, false);
}

TEST_F(InferenceServiceTest, ClientDisconnectIsNotABackendError) {
  upstream->stream_status = kClientClosedRequest;
  run_stream();
  const auto snapshot = metrics->snapshot();
  EXPECT_EQ(snapshot.requests_total, 1U);
  EXPECT_EQ(snapshot.errors_total, 0U);
}

TEST_F(InferenceServiceTest, BufferedRequestsHaveNoFirstTokenTime) {
  (void)service->execute(service->prepare(chat("hi"), ApiKind::ChatCompletions));
  EXPECT_DOUBLE_EQ(metrics->snapshot().recent_requests.at(0).time_to_first_token_ms, 0.0);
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
