#pragma once
struct Logger { explicit Logger(const char*) {} };
#define LOG_WARN(logger, ...) (void)(logger)
