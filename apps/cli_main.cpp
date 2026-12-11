#include "cli_main.hpp"

#include <exception>
#include <iostream>

int run_cli(int argc, char** argv, const std::string& usage,
            const std::function<int(const CliArgs&)>& body) {
  try {
    const CliArgs args(argc, argv);
    if (args.has("help")) {
      std::cout << usage;
      return 0;
    }
    return body(args);
  } catch (const std::exception& error) {
    std::cerr << "error: " << error.what() << '\n' << usage;
    return 1;
  }
}
