#pragma once

#include <hiredis/hiredis.h>
#include <string>
#include <stdexcept>

class RedisClient {
public:
    explicit RedisClient(const std::string& url);
    ~RedisClient();

    RedisClient(const RedisClient&) = delete;
    RedisClient& operator=(const RedisClient&) = delete;

    // Blocking pop. Returns empty string on timeout.
    std::string blpop(const std::string& key, int timeoutSeconds = 5);

    // LPUSH a string.
    void lpush(const std::string& key, const std::string& value);

    // SET with TTL.
    void setex(const std::string& key, int ttl, const std::string& value);

    redisContext* ctx() { return ctx_; }

private:
    redisContext* ctx_ = nullptr;
};