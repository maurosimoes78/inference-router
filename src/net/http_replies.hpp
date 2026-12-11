#pragma once

#include <string>

#include <httplib.h>

#include "ir/upstream/openai_protocol.hpp"
#include "wire/wire_format.hpp"

namespace ir::net {

using wire::error_body;
using wire::kEventStreamType;
using wire::kHealthPath;
using wire::kInvalidRequestError;
using wire::kJsonType;
using wire::to_text;

inline void reply_json(httplib::Response& response, const nlohmann::json& body, int status = 200) {
  response.status = status;
  response.set_content(to_text(body), kJsonType);
}

inline void reply_error(httplib::Response& response, int status, const std::string& message,
                        const char* type) {
  reply_json(response, error_body(message, type), status);
}

// Parses a request body, refusing nesting deeper than kMaxJsonDepth. Returns
// a discarded value (and writes a 400) when the body cannot be used.
inline nlohmann::json parse_body(const httplib::Request& request, httplib::Response& response) {
  if (nesting_exceeds(request.body, kMaxJsonDepth)) {
    reply_error(response, 400, "body is nested too deeply", kInvalidRequestError);
    return nlohmann::json(nlohmann::json::value_t::discarded);
  }
  auto body = nlohmann::json::parse(request.body, nullptr, false);
  if (body.is_discarded()) reply_error(response, 400, "body is not valid JSON", kInvalidRequestError);
  return body;
}

// OpenAI model list wrapper and one entry of it.
inline nlohmann::json model_entry(const std::string& id) {
  return {{"id", id}, {"object", "model"}};
}

inline nlohmann::json model_list(nlohmann::json data) {
  return {{"object", "list"}, {"data", std::move(data)}};
}

// Registers both OpenAI completion endpoints and the health check, so every
// server built on this library exposes them the same way. `complete` is
// called with the endpoint's ApiKind.
template <typename Handler>
void register_openai_routes(httplib::Server& server, Handler complete) {
  for (const auto kind : {ApiKind::ChatCompletions, ApiKind::Completions}) {
    server.Post(std::string(upstream_path(kind)),
                [complete, kind](const httplib::Request& req, httplib::Response& res) {
                  complete(req, res, kind);
                });
  }
  server.Get(kHealthPath, [](const httplib::Request&, httplib::Response& res) {
    reply_json(res, {{"status", "ok"}});
  });
}

// Headers and body of a server-sent event stream produced by `provider`.
template <typename Provider>
void reply_event_stream(httplib::Response& response, Provider provider) {
  response.set_header("Cache-Control", "no-cache");
  response.set_chunked_content_provider(kEventStreamType, std::move(provider));
}

}  // namespace ir::net
