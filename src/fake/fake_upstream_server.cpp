#include "ir/fake/fake_upstream_server.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <stdexcept>
#include <thread>

#include <httplib.h>

#include <nlohmann/json.hpp>

#include "net/background_listener.hpp"

namespace ir {
namespace {

using nlohmann::json;
using std::chrono::duration;

constexpr std::array<const char*, 16> kVocabulary = {
    "The",    " router", " keeps",  " small",  " prompts", " on",     " the",     " light",
    " model", " and",    " sends",  " harder", " ones",    " to",     " the big", " one."};

constexpr int kMaxTokens = 4096;

long long unix_seconds() {
  return std::chrono::duration_cast<std::chrono::seconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

std::string token_at(int index) {
  return kVocabulary[static_cast<std::size_t>(index) % kVocabulary.size()];
}

int requested_tokens(const json& body, int fallback) {
  for (const char* key : {"max_tokens", "max_completion_tokens", "n_predict"}) {
    if (body.contains(key) && body[key].is_number_integer()) {
      return std::clamp(body[key].get<int>(), 1, kMaxTokens);
    }
  }
  return fallback;
}

int prompt_tokens(const json& body) {
  const auto text = body.contains("messages") ? body["messages"].dump()
                                              : body.value("prompt", json("")).dump();
  return static_cast<int>(text.size() / 4);
}

}  // namespace

struct FakeUpstreamServer::Impl {
  Options options;
  httplib::Server server;
  net::BackgroundListener listener{server, 16};
  std::atomic<bool> stopping{false};
  std::atomic<unsigned long long> served{0};

  explicit Impl(Options opts) : options(std::move(opts)) {
    if (options.tokens_per_second <= 0.0) throw std::invalid_argument("tokens_per_second must be > 0");

    server.Post("/v1/chat/completions", [this](const httplib::Request& req, httplib::Response& res) {
      complete(req, res, /*chat=*/true);
    });
    server.Post("/v1/completions", [this](const httplib::Request& req, httplib::Response& res) {
      complete(req, res, /*chat=*/false);
    });
    server.Get("/v1/models", [this](const httplib::Request&, httplib::Response& res) {
      const json models = {{"object", "list"},
                           {"data", {{{"id", options.model}, {"object", "model"}}}}};
      res.set_content(models.dump(), "application/json");
    });
    server.Get("/health", [](const httplib::Request&, httplib::Response& res) {
      res.set_content(R"({"status":"ok"})", "application/json");
    });
  }

  [[nodiscard]] duration<double> token_period() const {
    return duration<double>(1.0 / options.tokens_per_second);
  }

  void pause(duration<double> span) const {
    std::this_thread::sleep_for(std::chrono::duration_cast<std::chrono::microseconds>(span));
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
            {"created", unix_seconds()},
            {"model", options.model}};
  }

  static json usage(int prompt, int completion) {
    return {{"prompt_tokens", prompt},
            {"completion_tokens", completion},
            {"total_tokens", prompt + completion}};
  }

  void complete(const httplib::Request& req, httplib::Response& res, bool chat) {
    const auto body = json::parse(req.body, nullptr, false);
    if (body.is_discarded() || !body.is_object()) {
      res.status = 400;
      res.set_content(R"({"error":{"message":"invalid JSON"}})", "application/json");
      return;
    }
    ++served;
    const int tokens = requested_tokens(body, options.default_max_tokens);
    const int prompt = prompt_tokens(body);

    if (!body.value("stream", false)) {
      pause(options.first_token_delay + token_period() * tokens);
      std::string text;
      for (int i = 0; i < tokens; ++i) text += token_at(i);
      json response = envelope(chat, false);
      response["choices"] = json::array({choice(chat, text, "length", false)});
      response["usage"] = usage(prompt, tokens);
      res.set_content(response.dump(), "application/json");
      return;
    }

    const bool include_usage =
        body.contains("stream_options") && body["stream_options"].value("include_usage", false);
    res.set_chunked_content_provider(
        "text/event-stream",
        [this, chat, tokens, prompt, include_usage](std::size_t, httplib::DataSink& sink) {
          const auto send = [&sink](const json& payload) {
            const auto frame = "data: " + payload.dump() + "\n\n";
            return sink.write(frame.data(), frame.size());
          };
          pause(options.first_token_delay);
          for (int i = 0; i < tokens; ++i) {
            if (stopping) return false;
            if (i > 0) pause(token_period());
            json chunk = envelope(chat, true);
            chunk["choices"] = json::array({choice(chat, token_at(i), nullptr, true)});
            if (!send(chunk)) return false;
          }
          json last = envelope(chat, true);
          last["choices"] = json::array({choice(chat, "", "length", true)});
          send(last);
          if (include_usage) {
            json tail = envelope(chat, true);
            tail["choices"] = json::array();
            tail["usage"] = usage(prompt, tokens);
            send(tail);
          }
          constexpr std::string_view done = "data: [DONE]\n\n";
          sink.write(done.data(), done.size());
          sink.done();
          return true;
        });
  }
};

FakeUpstreamServer::FakeUpstreamServer(Options options)
    : impl_(std::make_unique<Impl>(std::move(options))) {}

FakeUpstreamServer::~FakeUpstreamServer() { stop(); }

void FakeUpstreamServer::start() { impl_->listener.start(impl_->options.host, impl_->options.port); }

void FakeUpstreamServer::stop() {
  if (!impl_->listener.running()) return;
  impl_->stopping = true;
  impl_->listener.stop();
}

int FakeUpstreamServer::port() const noexcept { return impl_->listener.port(); }

std::string FakeUpstreamServer::base_url() const {
  return "http://" + impl_->options.host + ":" + std::to_string(port());
}

unsigned long long FakeUpstreamServer::requests_served() const noexcept {
  return impl_->served.load();
}

}  // namespace ir
