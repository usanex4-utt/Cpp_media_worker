
#pragma once

#include <string>
#include <mutex>
#include <stdexcept>

#include <hiredis/hiredis.h>
#include <hiredis/hiredis_ssl.h>

class RedisClient {
public:
    explicit RedisClient(const std::string& url);
    ~RedisClient();

    RedisClient(const RedisClient&) = delete;
    RedisClient& operator=(const RedisClient&) = delete;

    std::string blpop(
        const std::string& key,
        int timeoutSeconds
    );

    void lpush(
        const std::string& key,
        const std::string& value
    );

    void setex(
        const std::string& key,
        int ttl,
        const std::string& value
    );

private:
    std::string url_;

    redisContext* ctx_ = nullptr;
    redisSSLContext* ssl_ctx_ = nullptr;

    std::mutex mutex_;

    void connect();
    void disconnect();
    void reconnect();

    void checkReply(
        redisReply* reply,
        const std::string& command
    );
};
