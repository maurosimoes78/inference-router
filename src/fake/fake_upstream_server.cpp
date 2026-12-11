#include "ir/fake/fake_upstream_server.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <cmath>
#include <stdexcept>

#include <httplib.h>

#include <nlohmann/json.hpp>

#include "ir/domain/epoch.hpp"
#include "ir/upstream/openai_protocol.hpp"
#include "net/background_listener.hpp"
#include "net/http_replies.hpp"

namespace ir {
namespace {

using nlohmann::json;
using std::chrono::duration;

constexpr std::array<const char*, 16> kVocabulary = {
    "The",    " router", " keeps",  " small",  " prompts", " on",     " the",     " light",
    " model", " and",    " sends",  " harder", " ones",    " to",     " the big", " one."};

constexpr int kMaxTokens = 4096;
constexpr double kMinTokensPerSecond = 1e-3;
constexpr std::size_t kThreads = 16;
constexpr auto kLongestPause = std::chrono::hours(1);

std::string token_at(int index) {
  return kVocabulary[static_cast<std::size_t>(index) % kVocabulary.size()];
}

}  // namespace

struct FakeUpstreamServer::Impl {
  Options options;
  httplib::Server server;
  std::atomic<bool> stopping{false};
  std::atomic<unsigned long long> served{0};
  mutable std::mutex mutex;
  mutable std::condition_variable wake;
  // Declared last: it is stopped before the members it signals go away.
  net::BackgroundListener listener{server, kThreads, [this](bool value) { set_stopping(value); }};

  explicit Impl(Options opts) : options(std::move(opts)) {
    if (!std::isfinite(options.tokens_per_second) || options.tokens_per_second < kMinTokensPerSecond) {
      throw std::invalid_argument("tokens_per_second must be a finite number >= 0.001");
    }

    net::register_openai_routes(
        server, [this](const httplib::Request& req, httplib::Response& res, ApiKind kind) {
          complete(req, res, kind == ApiKind::ChatCompletions);
        });
    server.Get(std::string(kModelsPath), [this](const httplib::Request&, httplib::Response& res) {
      net::reply_json(res, net::model_list(json::array({net::model_entry(options.model)})));
    });
  }

  void set_stopping(bool value) {
    {
      const std::lock_guard lock(mutex);
      stopping = value;
    }
    wake.notify_all();
  }

  [[nodiscard]] duration<double> token_period() const {
    return duration<double>(1.0 / options.tokens_per_second);
  }

  // Sleeps for `span` unless the server stops first; returns false then.
  [[nodiscard]] bool pause(duration<double> span) const {
    const auto capped = std::min(span, duration<double>(kLongestPause));
    std::unique_lock lock(mutex);
    return !wake.wait_for(lock, std::chrono::duration_cast<std::chrono::microseconds>(capped),
                          [this] { return stopping.load(); });
  }

  [[nodiscard]] json choice(bool chat, const std::string& text, const char* finish,
                            bool delta) const {
    json entry = {{"index", 0}, {"finish_reason", finish ? json(finish) : json(nullptr)}};
    if (!chat) {
      entry["text"] = text;
    } else if (delta) {
      entry["delta"] = {{"content", text}};
    } else {
      entry["message"] = {{"role", "assistant"}, {"content", text}};
    }
    return entry;
  }

  [[nodiscard]] json envelope(bool chat, bool chunk) const {
    return {{"id", "fake-" + std::to_string(served.load())},
            {"object", chat ? (chunk ? "chat.completion.chunk" : "chat.completion")
                            : "text_completion"},
            {"created", to_epoch_ms(std::chrono::system_clock::now()) / 1000},
            {"model", options.model}};
  }

  static json usage(int prompt, int completion) {
    return {{"prompt_tokens", prompt},
            {"completion_tokens", completion},
            {"total_tokens", prompt + completion}};
  }

  void complete(const httplib::Request& req, httplib::Response& res, bool chat) {
    const auto body = net::parse_body(req, res);
    if (body.is_discarded()) return;
    ChatRequest request;
    try {
      request = parse_request(body, chat ? ApiKind::ChatCompletions : ApiKind::Completions);
    } catch (const std::invalid_argument& error) {
      return net::reply_error(res, 400, error.what(), net::kInvalidRequestError);
    }
    ++served;
    const int tokens =
        std::clamp(request.max_tokens.value_or(options.default_max_tokens), 1, kMaxTokens);
    const auto prompt = static_cast<int>(estimate_tokens(prompt_text(request)));

    if (!request.stream) {
      if (!pause(options.first_token_delay + token_period() * tokens)) {
        return net::reply_error(res, 503, "server is stopping", net::kServerError);
      }
      std::string text;
      for (int i = 0; i < tokens; ++i) text += token_at(i);
      json response = envelope(chat, false);
      response["choices"] = json::array({choice(chat, text, "length", false)});
      response["usage"] = usage(prompt, tokens);
      net::reply_json(res, response);
      return;
    }

    const auto options_it = body.find("stream_options");
    const bool include_usage =
        options_it != body.end() && json_flag(*options_it, "include_usage");
    net::reply_event_stream(
        res, [this, chat, tokens, prompt, include_usage](std::size_t, httplib::DataSink& sink) {
          // Runs outside httplib's exception handling: nothing may escape.
          try {
            return stream_tokens(sink, chat, tokens, prompt, include_usage);
          } catch (...) {
            return false;
          }
        });
  }

  bool stream_tokens(httplib::DataSink& sink, bool chat, int tokens, int prompt,
                     bool include_usage) const {
    const auto send = [&sink](std::string_view data) {
      const auto frame = net::sse_frame(data);
      return sink.write(frame.data(), frame.size());
    };
    if (!pause(options.first_token_delay)) return false;
    for (int i = 0; i < tokens; ++i) {
      if (i > 0 && !pause(token_period())) return false;
      json chunk = envelope(chat, true);
      chunk["choices"] = json::array({choice(chat, token_at(i), nullptr, true)});
      if (!send(net::to_text(chunk))) return false;
    }
    json last = envelope(chat, true);
    last["choices"] = json::array({choice(chat, "", "length", true)});
    send(net::to_text(last));
    if (include_usage) {
      json tail = envelope(chat, true);
      tail["choices"] = json::array();
      tail["usage"] = usage(prompt, tokens);
      send(net::to_text(tail));
    }
    send(kStreamDone);
    sink.done();
    return true;
  }
};

FakeUpstreamServer::FakeUpstreamServer(Options options)
    : impl_(std::make_unique<Impl>(std::move(options))) {}

FakeUpstreamServer::~FakeUpstreamServer() { stop(); }

void FakeUpstreamServer::start() { impl_->listener.start(impl_->options.host, impl_->options.port); }

void FakeUpstreamServer::stop() { impl_->listener.stop(); }

int FakeUpstreamServer::port() const noexcept { return impl_->listener.port(); }

std::string FakeUpstreamServer::base_url() const {
  return "http://" + impl_->options.host + ":" + std::to_string(port());
}

unsigned long long FakeUpstreamServer::requests_served() const noexcept {
  return impl_->served.load();
}

}  // namespace ir
