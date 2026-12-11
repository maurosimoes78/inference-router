#pragma once

#include <string_view>

namespace ir {

// Where the router listens unless told otherwise.
inline constexpr std::string_view kDefaultListenHost = "127.0.0.1";
inline constexpr int kDefaultListenPort = 8080;

}  // namespace ir
