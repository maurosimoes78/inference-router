#pragma once

#include <functional>
#include <string>

#include "cli_args.hpp"

// Execute Around for the tools' main(): parses the arguments, answers --help,
// runs `body` (the tool itself, passed in as a function object) and turns any
// exception into an error message plus the usage text and exit code 1.
int run_cli(int argc, char** argv, const std::string& usage,
            const std::function<int(const CliArgs&)>& body);
