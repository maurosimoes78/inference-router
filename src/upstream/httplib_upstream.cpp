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
    response.body.append(chunk);
    return true;
  };

  const auto result = client.send(request);
  // A read error after the headers is a truncated stream, not a success.
  if (!result && result.error() == httplib::Error::Canceled) {
    return UpstreamResponse{kClientClosedRequest, "client closed request", wire::kTextType};
  }
  if (!result) return unreachable(result);
  return response;
}

}  // namespace ir
