// Stand-in for the SDK's rex/logging.h, for osk_harness.cpp only: prints the format string.
#pragma once
#include <cstdio>
#define REXLOG_INFO(fmt, ...) std::printf("log: %s\n", fmt)
