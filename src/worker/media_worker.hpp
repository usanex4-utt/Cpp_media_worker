#pragma once

#include <string>

inline constexpr const char* kJobQueue = "usanex:jobs:media";
inline constexpr const char* kResultQueue = "usanex:jobs:media:results";

// Consumes media jobs from Redis forever, reconnecting on failure.
void runMediaWorker(const std::string& redisUrl);
