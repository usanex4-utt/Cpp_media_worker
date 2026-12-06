
#pragma once

#include <string>
#include <mutex>
#include <stdexcept>

#include <hiredis/hiredis.h>
#include <hiredis/hiredis_ssl.h>

class RedisClient {
public:

    // Constructor
    explicit RedisClient(const std::string& url);

    // Destructor
    ~RedisClient();

    // Disable copy constructor
    RedisClient(const RedisClient&) = delete;

    // Disable copy assignment
    RedisClient& operator=(const RedisClient&) = delete;

    // Redis BLPOP
    // Waits for a job from Redis queue.
    // Returns empty string when timeout expires.
    std::string blpop(
        const std::string& key,
        int timeoutSeconds
    );

    // Redis LPUSH
    void lpush(
        const std::string& key,
        const std::string& value
    );

    // Redis SETEX
    void setex(
        const std::string& key,
        int ttl,
        const std::string& value
    );

    // Redis GET
    // Returns empty string when key does not exist.
    std::string get(const std::string& key);

private:

    // Redis connection URL
    std::string url_;

    // Hiredis connection context
    redisContext* ctx_ = nullptr;

    // Redis TLS context
    redisSSLContext* ssl_ctx_ = nullptr;

    // Protect shared Redis connection
    std::mutex mutex_;

    // Establish Redis connection
    void connect();

    // Close Redis and TLS connections
    void disconnect();

    // Reconnect Redis
    void reconnect();

    // Validate Redis command response
    void checkReply(
        redisReply* reply,
        const std::string& command
    );
};
