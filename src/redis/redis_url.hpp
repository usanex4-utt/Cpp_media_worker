#pragma once

#include <string>

struct RedisConfig {
    std::string host;
    std::string username;
    std::string password;
    int port = 6379;
    bool tls = false;
};

// Parses redis:// and rediss:// URLs. Throws std::runtime_error when invalid.
RedisConfig parseRedisUrl(const std::string& url);
