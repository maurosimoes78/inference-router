#include <gtest/gtest.h>

#include <limits>

#include <nlohmann/json.hpp>

#include "ir/upstream/openai_protocol.hpp"
#include "test_support.hpp"
#include "wire/wire_format.hpp"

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
      "data: {\"choices\":[{\"delta\":{\"role\":\"assistant\"}}]}\n\n" +
      test::content_delta("Hel") +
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
  meter.feed(test::content_delta("a"));
  meter.feed("data: {\"choices\":[],\"usage\":{\"completion_tokens\":5}}\n\n");
  EXPECT_EQ(meter.tokens(), 5U);
}

TEST(TokenMeter, RecordsTimeOfFirstContent) {
  TokenMeter meter;
  const auto t0 = Clock::now();
  meter.feed("data: {\"choices\":[{\"delta\":{\"role\":\"assistant\"}}]}\n\n", t0);
  EXPECT_FALSE(meter.first_token_at());
  meter.feed(test::content_delta("x"), t0 + std::chrono::seconds(1));
  meter.feed(test::content_delta("y"), t0 + std::chrono::seconds(2));
  EXPECT_EQ(*meter.first_token_at(), t0 + std::chrono::seconds(1));
}

TEST(ParseRequest, NullOptionalFieldsMeanNotSet) {
  const auto request = parse_request(
      json::parse(R"({"stream":null,"messages":[{"role":null,"content":"x"}]})"),
      ApiKind::ChatCompletions);
  EXPECT_FALSE(request.stream);
  EXPECT_EQ(request.messages.at(0).role, "user");
  EXPECT_FALSE(json_flag(json::parse(R"({"include_usage":null})"), "include_usage"));
  EXPECT_TRUE(json_flag(json::parse(R"({"include_usage":true})"), "include_usage"));
}

TEST(ParseRequest, ClampsHugeTokenLimits) {
  const auto huge = parse_request(
      json::parse(R"({"messages":[{"role":"user","content":"x"}],"max_tokens":4294967296})"),
      ApiKind::ChatCompletions);
  EXPECT_EQ(huge.max_tokens, std::numeric_limits<int>::max());
  const auto negative = parse_request(
      json::parse(R"({"messages":[{"role":"user","content":"x"}],"max_tokens":-5})"),
      ApiKind::ChatCompletions);
  EXPECT_EQ(negative.max_tokens, 0);
}

TEST(NestingExceeds, CountsBracketsOutsideStrings) {
  EXPECT_FALSE(nesting_exceeds(R"({"a":[[1]]})", 3));
  EXPECT_TRUE(nesting_exceeds(R"({"a":[[[1]]]})", 3));
  EXPECT_FALSE(nesting_exceeds(R"({"a":"[[[[[["]]]]"})", 1));
  EXPECT_TRUE(nesting_exceeds(std::string(100000, '[') + std::string(100000, ']'), kMaxJsonDepth));
}

TEST(ParseRequest, MistypedOptionalFieldsAreIgnored) {
  const auto request = parse_request(
      json::parse(R"({"model":5,"max_tokens":"x","stream":"yes","messages":[{"role":7,"content":"x"}]})"),
      ApiKind::ChatCompletions);
  EXPECT_TRUE(request.model.empty());
  EXPECT_FALSE(request.max_tokens);
  EXPECT_FALSE(request.stream);
  EXPECT_EQ(request.messages.at(0).role, "user");
}

TEST(TokenMeter, CountsReasoningAndToolCallDeltas) {
  TokenMeter meter;
  meter.feed("data: {\"choices\":[{\"delta\":{\"reasoning_content\":\"hmm\"}}]}\n\n");
  meter.feed("data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0}]}}]}\n\n");
  meter.feed("data: {\"choices\":[{\"delta\":{\"tool_calls\":[]}}]}\n\n");
  EXPECT_EQ(meter.deltas(), 2U);
  EXPECT_TRUE(meter.first_token_at());
}

TEST(TokenMeter, MeasuresDecodeSpeedBetweenFirstAndLastDelta) {
  TokenMeter meter;
  const auto t0 = Clock::now();
  const std::string delta = test::content_delta("x");
  for (int i = 0; i < 11; ++i) meter.feed(delta, t0 + std::chrono::milliseconds(100 * i));
  ASSERT_TRUE(meter.tokens_per_second());
  EXPECT_DOUBLE_EQ(*meter.tokens_per_second(), 10.0);  // 10 intervals over 1 s

  meter.feed("data: {\"choices\":[],\"usage\":{\"completion_tokens\":22}}\n\n");
  EXPECT_DOUBLE_EQ(*meter.tokens_per_second(), 20.0);  // two tokens per delta
}

TEST(TokenMeter, DoesNotGuessSpeedFromABurst) {
  TokenMeter meter;
  const auto t0 = Clock::now();
  meter.feed(test::content_delta("a") + test::content_delta("b") +
             "data: {\"choices\":[],\"usage\":{\"completion_tokens\":300}}\n\n",
             t0);
  EXPECT_FALSE(meter.tokens_per_second());
  EXPECT_EQ(meter.tokens(), 300U);
}

TEST(TokenMeter, FinishParsesUnterminatedLine) {
  TokenMeter meter;
  meter.feed("data: {\"choices\":[{\"delta\":{\"content\":\"a\"}}]}");
  EXPECT_EQ(meter.tokens(), 0U);
  meter.finish();
  EXPECT_EQ(meter.tokens(), 1U);
}

TEST(TokenMeter, DropsOversizedLinesAndRecovers) {
  TokenMeter meter;
  meter.feed("data: ");
  for (int i = 0; i < 40; ++i) meter.feed(std::string(64 * 1024, 'x'));  // 2.5 MiB, no newline
  meter.feed("tail of the junk line\n\n" + test::content_delta("ok"));
  EXPECT_EQ(meter.tokens(), 1U);
}

TEST(WireFormat, FindsCompleteEventsWithAnyLineEnding) {
  EXPECT_EQ(wire::complete_events_length("data: a\n\ndata: b"), 9U);
  EXPECT_EQ(wire::complete_events_length("data: a\r\n\r\ndata: b"), 11U);
  EXPECT_EQ(wire::complete_events_length("data: a\r\rdata: b"), 9U);
  EXPECT_EQ(wire::complete_events_length("data: a\n"), 0U);
  EXPECT_EQ(wire::complete_events_length("data: a\n\r\ndata: b"), 10U);  // mixed endings
  EXPECT_EQ(wire::complete_events_length("data: a\n\rdata: b"), 9U);
  EXPECT_EQ(wire::complete_events_length("a\n\nb\n\nc"), 6U);  // the last blank line wins
}

TEST(TokenMeter, AcceptsEveryLineEndingEvenWhenSplit) {
  for (const std::string ending : {"\n", "\r\n", "\r"}) {
    const std::string stream = "data: {\"choices\":[{\"delta\":{\"content\":\"a\"}}]}" + ending + ending +
                               "data: {\"choices\":[{\"delta\":{\"content\":\"b\"}}]}" + ending + ending +
                               "data: [DONE]" + ending + ending;
    for (std::size_t split = 1; split < stream.size(); ++split) {
      TokenMeter meter;
      meter.feed(std::string_view(stream).substr(0, split));
      meter.feed(std::string_view(stream).substr(split));
      meter.finish();
      EXPECT_EQ(meter.tokens(), 2U) << "ending " << ending.size() << " split " << split;
      EXPECT_TRUE(meter.done());
    }
  }
}

TEST(TokenMeter, KeepsALineOfExactlyTheLimitEndedByASplitCrLf) {
  const std::string head = R"(data: {"choices":[{"delta":{"content":")";
  const std::string tail = R"("}}]})";
  const std::size_t limit = 1u << 20;  // TokenMeter's longest kept line
  const std::string line = head + std::string(limit - head.size() - tail.size(), 'x') + tail;
  ASSERT_EQ(line.size(), limit);
  TokenMeter meter;
  meter.feed(line + "\r");
  meter.feed("\n\r\n");
  EXPECT_EQ(meter.tokens(), 1U);
}

TEST(TokenMeter, IgnoresGarbage) {
  TokenMeter meter;
  meter.feed("data: not json\n\nevent: ping\n\ndata: {\"choices\":\"x\"}\n\n");
  EXPECT_EQ(meter.tokens(), 0U);
  EXPECT_FALSE(meter.done());
}

}  // namespace
}  // namespace ir
