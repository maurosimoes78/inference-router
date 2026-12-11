#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>

#include <httplib.h>

#include "ir/upstream/openai_protocol.hpp"
#include "wire/wire_format.hpp"

namespace ir::net {

using wire::error_body;
using wire::kEventStreamType;
using wire::kHealthPath;
using wire::kInvalidRequestError;
using wire::kJsonType;
using wire::sse_frame;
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

// Writes one server-sent event; false when the client has gone away.
inline bool write_event(httplib::DataSink& sink, std::string_view data, std::string_view event = {}) {
  const auto frame = sse_frame(data, event);
  return sink.write(frame.data(), frame.size());
}

// Parses the body and hands it to `read`. Invalid JSON, or an
// std::invalid_argument thrown by `read`, is answered with a 400 and an
// empty result.
template <typename Read>
auto read_request(const httplib::Request& request, httplib::Response& response, Read read)
    -> std::optional<std::invoke_result_t<Read, nlohmann::json&&>> {
  auto body = parse_body(request, response);
  if (body.is_discarded()) return std::nullopt;
  try {
    return read(std::move(body));
  } catch (const std::invalid_argument& error) {
    reply_error(response, 400, error.what(), kInvalidRequestError);
    return std::nullopt;
  }
}

// Headers and body of a server-sent event stream produced by `provider`.
template <typename Provider>
void reply_event_stream(httplib::Response& response, Provider provider) {
  response.set_header("Cache-Control", "no-cache");
  response.set_chunked_content_provider(kEventStreamType, std::move(provider));
}

}  // namespace ir::net
