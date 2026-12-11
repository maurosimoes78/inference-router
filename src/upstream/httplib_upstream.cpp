#include <httplib.h>

#include "ir/upstream/upstream_client.hpp"

namespace ir {
namespace {

httplib::Client make_client(const Backend& backend, const HttplibUpstream::Timeouts& timeouts) {
  httplib::Client client(backend.base_url);
  client.set_connection_timeout(timeouts.connect);
  client.set_read_timeout(timeouts.read);
  client.set_keep_alive(false);
  return client;
}

}  // namespace

HttplibUpstream::HttplibUpstream() : HttplibUpstream(Timeouts{}) {}

HttplibUpstream::HttplibUpstream(Timeouts timeouts) : timeouts_(timeouts) {}

UpstreamResponse HttplibUpstream::post(const Backend& backend, const std::string& path,
                                       const std::string& body) {
  auto client = make_client(backend, timeouts_);
  const auto result = client.Post(path, body, "application/json");
  if (!result) return UpstreamResponse{0, httplib::to_string(result.error()), "text/plain"};
  return UpstreamResponse{result->status, result->body,
                          result->get_header_value("Content-Type")};
}

int HttplibUpstream::post_stream(const Backend& backend, const std::string& path,
                                 const std::string& body, const ChunkSink& sink) {
  auto client = make_client(backend, timeouts_);

  httplib::Request request;
  request.method = "POST";
  request.path = path;
  request.body = body;
  request.set_header("Content-Type", "application/json");
  request.set_header("Accept", "text/event-stream");

  int status = 0;
  request.response_handler = [&status](const httplib::Response& response) {
    status = response.status;
    return true;
  };
  request.content_receiver = [&sink](const char* data, std::size_t length, std::uint64_t,
                                     std::uint64_t) {
    return sink(std::string_view(data, length));
  };

  const auto result = client.send(request);
  if (!result && status == 0) return 0;
  return status;
}

}  // namespace ir
