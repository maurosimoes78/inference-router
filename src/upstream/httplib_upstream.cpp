#include <algorithm>

#include <httplib.h>

#include "ir/upstream/httplib_upstream.hpp"

#include "wire/wire_format.hpp"

namespace ir {
namespace {

httplib::Client make_client(const Backend& backend, const HttplibUpstream::Timeouts& timeouts) {
  httplib::Client client(backend.base_url);
  client.set_connection_timeout(timeouts.connect);
  client.set_read_timeout(timeouts.read);
  client.set_keep_alive(false);
  return client;
}

constexpr std::size_t kMaxErrorBodyBytes = 64 * 1024;

UpstreamResponse unreachable(const httplib::Result& result) {
  return UpstreamResponse{0, httplib::to_string(result.error()), wire::kTextType};
}

}  // namespace

HttplibUpstream::HttplibUpstream() : HttplibUpstream(Timeouts{}) {}

HttplibUpstream::HttplibUpstream(Timeouts timeouts) : timeouts_(timeouts) {}

UpstreamResponse HttplibUpstream::post(const Backend& backend, const std::string& path,
                                       const std::string& body) {
  auto client = make_client(backend, timeouts_);
  const auto result = client.Post(path, body, wire::kJsonType);
  if (!result) return unreachable(result);
  return UpstreamResponse{result->status, result->body,
                          result->get_header_value(wire::kContentTypeHeader)};
}

UpstreamResponse HttplibUpstream::post_stream(const Backend& backend, const std::string& path,
                                              const std::string& body, const ChunkSink& sink) {
  auto client = make_client(backend, timeouts_);

  httplib::Request request;
  request.method = "POST";
  request.path = path;
  request.body = body;
  request.set_header(wire::kContentTypeHeader, wire::kJsonType);
  request.set_header("Accept", wire::kEventStreamType);

  UpstreamResponse response;
  request.response_handler = [&response](const httplib::Response& head) {
    response.status = head.status;
    response.content_type = head.get_header_value(wire::kContentTypeHeader);
    return true;
  };
  request.content_receiver = [&response, &sink](const char* data, std::size_t length,
                                                std::uint64_t, std::uint64_t) {
    const std::string_view chunk(data, length);
    if (response.ok()) return sink(chunk);
    // An error body is only reported, so it is capped; past the cap the
    // transfer is cut instead of buffering whatever the server sends.
    const auto room = kMaxErrorBodyBytes - std::min(response.body.size(), kMaxErrorBodyBytes);
    response.body.append(chunk.substr(0, room));
    return chunk.size() <= room;
  };

  const auto result = client.send(request);
  // A read error after the headers is a truncated stream, not a success.
  // A backend that answered with an error keeps its status even if the body
  // was cut (cap reached, connection dropped): that status is the news.
  if (!result && response.status != 0 && !response.ok()) return response;
  if (!result && result.error() == httplib::Error::Canceled) {
    return UpstreamResponse{kClientClosedRequest, "client closed request", wire::kTextType};
  }
  if (!result) return unreachable(result);
  // httplib skips the response handler for bodiless statuses such as 204.
  if (response.status == 0) response.status = result->status;
  return response;
}

}  // namespace ir
