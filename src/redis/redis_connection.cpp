// Connection lifecycle: socket, TLS and authentication.
#include "redis/redis_client.hpp"
#include "redis/redis_url.hpp"
#include "core/logger.hpp"

#include <sys/time.h>

#include <stdexcept>

namespace {

void initOpenSslOnce() {
    static std::once_flag flag;

    std::call_once(flag, [] {
        if (redisInitOpenSSL() != REDIS_OK) {
            throw std::runtime_error("Failed to initialize Redis OpenSSL");
        }
    });
}

} // namespace

RedisClient::RedisClient(const std::string& url) : url_(url) {
    connect();
}

RedisClient::~RedisClient() {
    std::lock_guard<std::mutex> lock(mutex_);
    disconnect();
}

void RedisClient::disconnect() {
    // Free the connection before the TLS context.
    if (ctx_) {
        redisFree(ctx_);
        ctx_ = nullptr;
    }

    if (sslCtx_) {
        redisFreeSSLContext(sslCtx_);
        sslCtx_ = nullptr;
    }
}

void RedisClient::connect() {
    disconnect();

    const RedisConfig config = parseRedisUrl(url_);

    if (config.tls) initOpenSslOnce();

    openSocket(config);

    if (config.tls) startTls(config);
    if (!config.password.empty()) authenticate(config);

    Logger::info("Redis connected successfully");
}

void RedisClient::openSocket(const RedisConfig& config) {
    const timeval timeout{10, 0};
    ctx_ = redisConnectWithTimeout(config.host.c_str(), config.port, timeout);

    if (ctx_ && !ctx_->err) return;

    const std::string error = ctx_ ? ctx_->errstr : "Redis allocation failed";
    disconnect();
    throw std::runtime_error("Redis connection failed: " + error);
}

void RedisClient::startTls(const RedisConfig& config) {
    redisSSLContextError sslError;
    sslCtx_ = redisCreateSSLContext(
        nullptr, nullptr, nullptr, nullptr, config.host.c_str(), &sslError);

    if (!sslCtx_) {
        disconnect();
        throw std::runtime_error("Redis TLS context creation failed");
    }

    if (redisInitiateSSLWithContext(ctx_, sslCtx_) != REDIS_OK) {
        const std::string error = ctx_->errstr;
        disconnect();
        throw std::runtime_error("Redis TLS handshake failed: " + error);
    }

    Logger::info("Redis TLS connection established");
}

void RedisClient::authenticate(const RedisConfig& config) {
    void* raw = config.username.empty()
        ? redisCommand(ctx_, "AUTH %b",
              config.password.data(), config.password.size())
        : redisCommand(ctx_, "AUTH %b %b",
              config.username.data(), config.username.size(),
              config.password.data(), config.password.size());

    const Reply reply(static_cast<redisReply*>(raw));

    if (!reply) {
        const std::string error = ctx_->errstr;
        disconnect();
        throw std::runtime_error("Redis AUTH failed: " + error);
    }

    const std::string message = reply->str ? reply->str : "Unknown AUTH error";

    if (reply->type != REDIS_REPLY_STATUS || message != "OK") {
        disconnect();
        throw std::runtime_error("Redis authentication rejected: " + message);
    }

    Logger::info("Redis authentication successful");
}

void RedisClient::reconnect() {
    Logger::warn("Redis reconnecting...");
    connect();
    Logger::info("Redis reconnected successfully");
}

void RedisClient::ensureConnected() {
    if (!ctx_ || ctx_->err) reconnect();
}
