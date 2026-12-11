#pragma once

namespace ir {

// HTTP 2xx: the only statuses counted as a successful request.
constexpr bool is_success_status(int status) noexcept { return status >= 200 && status < 300; }

}  // namespace ir
