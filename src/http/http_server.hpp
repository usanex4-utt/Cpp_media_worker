#pragma once

#include <string>

// Serves health and feed endpoints. Blocks forever; returns false if the
// server could not be started.
bool runHttpServer(int port, const std::string& redisUrl);
