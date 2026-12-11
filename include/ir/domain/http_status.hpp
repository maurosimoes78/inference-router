#pragma once

namespace ir {

// HTTP 2xx: the only statuses counted as a successful request.
constexpr bool is_success_status(int status) noexcept { return status >= 200 && status < 300; }

// Status recorded when the downstream client went away mid-stream (the
// convention nginx uses): neither a success nor a failure of the backend.
inline constexpr int kClientClosedRequest = 499;

// Status recorded for a stream the router cut because it is shutting down.
inline constexpr int kRouterStopping = 503;

}  // namespace ir
