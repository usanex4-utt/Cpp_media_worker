#pragma once

#include <hiredis/hiredis.h>
#include <hiredis/hiredis_ssl.h>

#include <memory>
#include <mutex>
#include <string>

struct RedisConfig;

// Thread-safe Redis connection with optional TLS.
class RedisClient {
public:
    explicit RedisClient(const std::string& url);
    ~RedisClient();

    RedisClient(const RedisClient&) = delete;
    RedisClient& operator=(const RedisClient&) = delete;

    // Returns an empty string when the timeout expires.
    std::string blpop(const std::string& key, int timeoutSeconds);

    void lpush(const std::string& key, const std::string& value);

    // Returns an empty string when the key does not exist.
    std::string get(const std::string& key);

private:
    struct ReplyDeleter {
        void operator()(redisReply* reply) const {
            if (reply) freeReplyObject(reply);
        }
    };
    using Reply = std::unique_ptr<redisReply, ReplyDeleter>;

    std::string url_;
    redisContext* ctx_ = nullptr;
    redisSSLContext* sslCtx_ = nullptr;
    std::mutex mutex_;

    void connect();
    void openSocket(const RedisConfig& config);
    void startTls(const RedisConfig& config);
    void authenticate(const RedisConfig& config);
    void disconnect();
    void reconnect();
    void ensureConnected();
    void checkReply(const Reply& reply, const std::string& command);
};
