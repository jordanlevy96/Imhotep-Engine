/** @file LoggedTestMain.h main() body for tests of code that logs. */
#pragma once

#include "util/Logger.h"

#include <doctest/doctest.h>

#include <string>

/// Run every test case with the engine logger writing to logPath.
inline int RunLoggedTests(int argc, char **argv, const std::string &logPath)
{
    imhotep::Logger::GetInstance().Initialize(logPath);
    const int result = doctest::Context(argc, argv).run();
    imhotep::Logger::GetInstance().Shutdown();
    return result;
}
