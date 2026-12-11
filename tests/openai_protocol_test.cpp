#include <gtest/gtest.h>

#include <nlohmann/json.hpp>

#include "ir/upstream/openai_protocol.hpp"

namespace ir {
namespace {

using nlohmann::json;
using Clock = TokenMeter::Clock;

TEST(ParseRequest, ReadsChatFields) {
  const auto request = parse_request(json::parse(R"({
    "model": "auto", "stream": true, "max_tokens": 128,
    "messages": [
      {"role": "system", "content": "Be brief."},
      {"role": "user", "content": [{"type": "text", "text": "Hello"},
                                    {"type": "image_url", "image_url": {"url": "x"}}]}
    ]})"),
                                     ApiKind::ChatCompletions);
  EXPECT_EQ(request.model, "auto");
  EXPECT_TRUE(request.stream);
  EXPECT_EQ(request.max_tokens, 128);
  ASSERT_EQ(request.messages.size(), 2U);
  EXPECT_EQ(request.messages[1].content, "Hello");
  EXPECT_EQ(prompt_text(request), "Be brief.\nHello");
}

TEST(ParseRequest, AcceptsAlternativeTokenLimits) {
  const auto request = parse_request(
      json::parse(R"({"messages":[{"role":"user","content":"x"}],"max_completion_tokens":9})"),
      ApiKind::ChatCompletions);
  EXPECT_EQ(request.max_tokens, 9);
}

TEST(ParseRequest, ReadsLegacyCompletionPrompt) {
  const auto single = parse_request(json::parse(R"({"prompt":"Once upon"})"), ApiKind::Completions);
  ASSERT_EQ(single.messages.size(), 1U);
  EXPECT_EQ(single.messages[0].content, "Once upon");
  const auto batch = parse_request(json::parse(R"({"prompt":["a","b"]})"), ApiKind::Completions);
  EXPECT_EQ(batch.messages.size(), 2U);
}

TEST(ParseRequest, RejectsMalformedBodies) {
  EXPECT_THROW(parse_request(json::array(), ApiKind::ChatCompletions), std::invalid_argument);
  EXPECT_THROW(parse_request(json::parse(R"({"messages":[]})"), ApiKind::ChatCompletions),
               std::invalid_argument);
  EXPECT_THROW(parse_request(json::parse(R"({"messages":[1]})"), ApiKind::ChatCompletions),
               std::invalid_argument);
  EXPECT_THROW(parse_request(json::parse(R"({"model":"x"})"), ApiKind::Completions),
               std::invalid_argument);
  EXPECT_THROW(parse_request(json::parse(R"({"prompt":42})"), ApiKind::Completions),
               std::invalid_argument);
}

TEST(CompletionTokens, PrefersReportedUsage) {
  EXPECT_EQ(completion_tokens(json::parse(
                R"({"usage":{"completion_tokens":17},"choices":[{"message":{"content":"hi"}}]})")),
            17U);
}

TEST(CompletionTokens, EstimatesWithoutUsage) {
  EXPECT_EQ(completion_tokens(json::parse(R"({"choices":[{"message":{"content":"12345678"}}]})")),
            2U);
  EXPECT_EQ(completion_tokens(json::parse(R"({"choices":[{"text":"1234"}]})")), 1U);
  EXPECT_EQ(estimate_tokens(""), 0U);
}

TEST(TokenMeter, CountsDeltasAcrossArbitraryChunkBoundaries) {
  const std::string stream =
      "data: {\"choices\":[{\"delta\":{\"role\":\"assistant\"}}]}\n\n"
      "data: {\"choices\":[{\"delta\":{\"content\":\"Hel\"}}]}\n\n"
      "data: {\"choices\":[{\"delta\":{\"content\":\"lo\"}}]}\r\n\r\n"
      ": keep-alive comment\n\n"
      "data: {\"choices\":[{\"text\":\"!\"}]}\n\n"
      "data: [DONE]\n\n";

  for (std::size_t split = 1; split < stream.size(); split += 7) {
    TokenMeter meter;
    for (std::size_t offset = 0; offset < stream.size(); offset += split) {
      meter.feed(std::string_view(stream).substr(offset, split));
    }
    EXPECT_EQ(meter.tokens(), 3U) << "split " << split;
    EXPECT_TRUE(meter.done());
    EXPECT_TRUE(meter.first_token_at());
  }
}

TEST(TokenMeter, ReportedUsageOverridesDeltaCount) {
  TokenMeter meter;
  meter.feed("data: {\"choices\":[{\"delta\":{\"content\":\"a\"}}]}\n\n");
  meter.feed("data: {\"choices\":[],\"usage\":{\"completion_tokens\":5}}\n\n");
  EXPECT_EQ(meter.tokens(), 5U);
}

TEST(TokenMeter, RecordsTimeOfFirstContent) {
  TokenMeter meter;
  const auto t0 = Clock::now();
  meter.feed("data: {\"choices\":[{\"delta\":{\"role\":\"assistant\"}}]}\n\n", t0);
  EXPECT_FALSE(meter.first_token_at());
  meter.feed("data: {\"choices\":[{\"delta\":{\"content\":\"x\"}}]}\n\n", t0 + std::chrono::seconds(1));
  meter.feed("data: {\"choices\":[{\"delta\":{\"content\":\"y\"}}]}\n\n", t0 + std::chrono::seconds(2));
  EXPECT_EQ(*meter.first_token_at(), t0 + std::chrono::seconds(1));
}

TEST(TokenMeter, IgnoresGarbage) {
  TokenMeter meter;
  meter.feed("data: not json\n\nevent: ping\n\ndata: {\"choices\":\"x\"}\n\n");
  EXPECT_EQ(meter.tokens(), 0U);
  EXPECT_FALSE(meter.done());
}

}  // namespace
}  // namespace ir
