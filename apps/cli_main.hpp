#pragma once

#include <functional>

#include "cli_args.hpp"

// Template Method for the tools' main(): parses the arguments, answers
// --help, runs `body` and turns any exception into an error message plus the
// usage text and exit code 1.
int run_cli(int argc, char** argv, const char* usage,
            const std::function<int(const CliArgs&)>& body);
