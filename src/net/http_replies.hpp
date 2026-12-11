#pragma once

#include <string>

#include <httplib.h>

#include "net/wire_format.hpp"

namespace ir::net {

inline void reply_json(httplib::Response& response, const nlohmann::json& body, int status = 200) {
  response.status = status;
  response.set_content(to_text(body), kJsonType);
}

inline void reply_error(httplib::Response& response, int status, const std::string& message,
                        const char* type) {
  reply_json(response, error_body(message, type), status);
}

inline void reply_health(httplib::Response& response) {
  reply_json(response, {{"status", "ok"}});
}

// Headers and body of a server-sent event stream produced by `provider`.
template <typename Provider>
void reply_event_stream(httplib::Response& response, Provider provider) {
  response.set_header("Cache-Control", "no-cache");
  response.set_chunked_content_provider(kEventStreamType, std::move(provider));
}

}  // namespace ir::net
